// 테스트 전용: 쿠킹된 데디케이티드 서버에서 벽 하나를 게임의 피격 경로로 뚫고, 같은 사격 판정으로 통과 여부를 확인한다.
// 에디터 자동화 테스트로는 서버 쿠킹 결과(렌더 데이터가 빠진 원본 등)를 재현할 수 없어서 개발용 서버 빌드에만 넣는다.
// 실행: BreachTestServer.exe /Game/Level/LV_Test -log -ExecCmds="BreachTest.ServerWallProbe [벽 액터 이름]"

#include "CoreMinimal.h"

#if UE_SERVER && WITH_DEV_AUTOMATION_TESTS

#include "BreachTest.h"
#include "ShooterWeapon.h"
#include "ShooterCharacter.h"
#include "Components/BreachableSurfaceComponent.h"
#include "Components/BreachSourceComponent.h"
#include "Components/BreachSurfaceProxy.h"
#include "Data/BreachSurfaceMaterial.h"
#include "Containers/Ticker.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "HAL/IConsoleManager.h"
#include "StaticMeshResources.h"

/** 테스트 전용: 조준만 카메라 대신 프로브가 정하고, 사격 판정과 서버 피격 처리는 무기 코드를 그대로 쓴다. */
struct FBreachServerWallProbeAccess
{
	static bool FireShot(AShooterWeapon& Weapon, FHitResult& OutHit, const FVector& Start, const FVector& Direction)
	{
		return Weapon.FireShot(OutHit, Start, Direction);
	}

	static void NotifyHit(AShooterWeapon& Weapon, const FHitResult& Hit, const FVector& Direction)
	{
		Weapon.ServerNotifyHit(Hit, Direction);
	}

	static float GetHitDamage(const AShooterWeapon& Weapon)
	{
		return Weapon.HitDamage;
	}
};

namespace
{
	// 표면 컴포넌트를 가진 무기는 권총 BP뿐이다. 레벨의 픽업 데이터 테이블이 참조하므로 서버 쿠킹에 포함된다.
	const TCHAR* PistolClassPath = TEXT("/Game/Variant_Shooter/Blueprints/Pickups/Weapons/BP_ShooterWeapon_HitScanPistol.BP_ShooterWeapon_HitScanPistol_C");
	// 사격 시작점은 앞면에서 이만큼 떨어진다. 무기 Sweep 반경보다 충분히 커야 시작부터 벽과 겹치지 않는다.
	constexpr double StartDistanceCm = 150.0;
	// 손상되지 않은 지점은 구멍에서 반폭의 이 비율만큼 옆이다.
	constexpr double IntactOffsetRatio = 0.7;
	// 한 발을 쏜 뒤 비동기 브리칭과 충돌 반영을 기다리는 시간. 지나도 막혀 있으면 같은 곳에 다시 쏜다.
	constexpr double ShotWaitSeconds = 1.0;
	// 처음 통과한 뒤 비동기 충돌 갱신이 끝나도록 기다렸다가 최종 판정한다.
	constexpr double SettleSeconds = 1.0;
	constexpr int32 MaxShots = 30;

	FString DescribeHit(const FHitResult& Hit)
	{
		if (!Hit.bBlockingHit)
		{
			return TEXT("no blocking hit");
		}

		const UPrimitiveComponent* Component = Hit.GetComponent();
		const FString ComponentClass = Component ? Component->GetClass()->GetName() : FString(TEXT("None"));
		return FString::Printf(TEXT("actor=%s component=%s(%s) distance=%.1f impact=%s"),
			*GetNameSafe(Hit.GetActor()), *GetNameSafe(Component), *ComponentClass, Hit.Distance, *Hit.ImpactPoint.ToString());
	}

	class FServerWallProbe
	{
	public:
		/** 대상 벽과 사격 지점을 정하고 파괴 전 판정을 확인한 뒤 첫 발을 쏜다. 실패하면 종료를 요청하고 false다. */
		bool Start(UWorld& InWorld, const TArray<FString>& Args);
		/** 구멍이 열릴 때까지 쏘고, 열리면 잠시 뒤 최종 판정한다. 끝나면 false다. */
		bool Tick();

	private:
		/** 무기의 사격 판정을 그대로 쓴다. 대상 벽에 막히면 true다. */
		bool TraceBlockedByWall(const FVector& Start, FHitResult& OutHit) const;
		void FireAtHole();
		void LogProxyChange();
		void Finish(bool bPassed, const FString& Reason);

		enum class EStage
		{
			Firing,
			Settling,
		};

		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Wall;
		TWeakObjectPtr<UBreachableSurfaceComponent> Surface;
		TWeakObjectPtr<AShooterCharacter> Holder;
		TWeakObjectPtr<AShooterWeapon> Weapon;
		FVector ShotDirection = FVector::ZeroVector;
		FVector HoleStart = FVector::ZeroVector;
		FVector IntactStart = FVector::ZeroVector;
		EStage Stage = EStage::Firing;
		int32 Shots = 0;
		double FirstShotTime = 0;
		double LastShotTime = 0;
		double OpenedTime = 0;
		bool bProxyRegistered = false;
	};

	bool FServerWallProbe::Start(UWorld& InWorld, const TArray<FString>& Args)
	{
		World = &InWorld;
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] start map=%s netMode=%d begunPlay=%d"),
			*InWorld.GetMapName(), static_cast<int32>(InWorld.GetNetMode()), InWorld.HasBegunPlay() ? 1 : 0);
		if (!InWorld.HasBegunPlay())
		{
			Finish(false, TEXT("world has not begun play"));
			return false;
		}

		// 1. 대상 벽: 인자로 이름을 받거나, 없으면 이름순 첫 벽이다.
		TArray<AActor*> Walls;
		for (TActorIterator<AActor> It(&InWorld); It; ++It)
		{
			if (It->FindComponentByClass<UBreachableSurfaceComponent>())
			{
				Walls.Add(*It);
			}
		}
		Walls.Sort([](const AActor& A, const AActor& B)
		{
			return A.GetName() < B.GetName();
		});

		AActor* Target = nullptr;
		for (AActor* Candidate : Walls)
		{
			UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] breachable actor: %s"), *Candidate->GetName());
			if (!Target && (Args.IsEmpty() || Candidate->GetName() == Args[0]))
			{
				Target = Candidate;
			}
		}
		if (!Target)
		{
			Finish(false, FString::Printf(TEXT("no matching breachable wall among %d"), Walls.Num()));
			return false;
		}
		Wall = Target;
		Surface = Target->FindComponentByClass<UBreachableSurfaceComponent>();

		const UStaticMesh* Mesh = Surface->GetStaticMesh();
		if (!Mesh)
		{
			Finish(false, FString::Printf(TEXT("%s has no static mesh"), *GetNameSafe(Surface.Get())));
			return false;
		}

		// 2. 쿠킹된 원본에 BreachSurfaceSource가 읽는 LOD0 버퍼가 남았는지 기록한다.
		const FStaticMeshRenderData* RenderData = Mesh->GetRenderData();
		const int32 LODCount = RenderData ? RenderData->LODResources.Num() : 0;
		uint32 LOD0Vertices = 0;
		int32 LOD0Indices = 0;
		bool bLOD0CPUAccess = false;
		if (LODCount > 0)
		{
			const FStaticMeshLODResources& LOD = RenderData->LODResources[0];
			LOD0Vertices = LOD.VertexBuffers.PositionVertexBuffer.GetNumVertices();
			LOD0Indices = LOD.IndexBuffer.GetNumIndices();
			bLOD0CPUAccess = LOD.VertexBuffers.PositionVertexBuffer.GetAllowCPUAccess()
				&& LOD.VertexBuffers.StaticMeshVertexBuffer.GetAllowCPUAccess()
				&& LOD.IndexBuffer.GetAllowCPUAccess();
		}
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] wall=%s surface=%s mesh=%s surfaceMaterial=%s renderData=%d lods=%d lod0Vertices=%u lod0Indices=%d lod0CpuAccess=%d"),
			*Target->GetName(), *Surface->GetName(), *Mesh->GetPathName(), *GetNameSafe(Surface->GetSurfaceMaterial()),
			RenderData ? 1 : 0, LODCount, LOD0Vertices, LOD0Indices, bLOD0CPUAccess ? 1 : 0);

		// 3. 앞면(로컬 -Y) 중앙과 옆 지점에서 +Y로 쏜다. 브리칭의 앞면 판정과 같은 기준이다.
		const FBoxSphereBounds LocalBounds = Mesh->GetBounds();
		const FVector Center = LocalBounds.Origin;
		const FVector Extent = LocalBounds.BoxExtent;
		const FTransform& Transform = Surface->GetComponentTransform();
		const double FrontY = Center.Y - Extent.Y;
		ShotDirection = Transform.TransformVectorNoScale(FVector::YAxisVector).GetSafeNormal();
		const FVector HolePoint = Transform.TransformPosition(FVector(Center.X, FrontY, Center.Z));
		const FVector IntactPoint = Transform.TransformPosition(FVector(Center.X + Extent.X * IntactOffsetRatio, FrontY, Center.Z));
		HoleStart = HolePoint - ShotDirection * StartDistanceCm;
		IntactStart = IntactPoint - ShotDirection * StartDistanceCm;
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] wallSize=%s direction=%s holePoint=%s intactPoint=%s separation=%.1f"),
			*(Extent * 2 * Transform.GetScale3D().GetAbs()).ToString(), *ShotDirection.ToString(), *HolePoint.ToString(),
			*IntactPoint.ToString(), FVector::Dist(HolePoint, IntactPoint));

		// 4. 게임 모드의 플레이어 캐릭터에게 게임과 같은 방식으로 권총을 지급한다.
		const AGameModeBase* GameMode = InWorld.GetAuthGameMode();
		UClass* PawnClass = GameMode ? GameMode->DefaultPawnClass.Get() : nullptr;
		if (!PawnClass || !PawnClass->IsChildOf<AShooterCharacter>())
		{
			Finish(false, FString::Printf(TEXT("default pawn %s is not a shooter character"), *GetNameSafe(PawnClass)));
			return false;
		}
		UClass* PistolClass = LoadClass<AShooterWeapon>(nullptr, PistolClassPath);
		if (!PistolClass)
		{
			Finish(false, FString::Printf(TEXT("cannot load %s"), PistolClassPath));
			return false;
		}

		FActorSpawnParameters HolderParams;
		HolderParams.SpawnCollisionHandlingOverride = ESpawnActorCollisionHandlingMethod::AlwaysSpawn;
		AShooterCharacter* SpawnedHolder = InWorld.SpawnActor<AShooterCharacter>(PawnClass, FTransform(ShotDirection.Rotation(), HoleStart - ShotDirection * 100.0), HolderParams);
		if (!SpawnedHolder)
		{
			Finish(false, TEXT("cannot spawn the weapon holder"));
			return false;
		}
		Holder = SpawnedHolder;
		SpawnedHolder->AddWeaponClass(TSubclassOf<AShooterWeapon>(PistolClass));
		for (TActorIterator<AShooterWeapon> It(&InWorld); It; ++It)
		{
			if (It->GetOwner() == SpawnedHolder)
			{
				Weapon = *It;
			}
		}
		if (!Weapon.IsValid())
		{
			Finish(false, TEXT("the holder did not receive the pistol"));
			return false;
		}

		const UBreachSourceComponent* Source = Weapon->FindComponentByClass<UBreachSourceComponent>();
		const FFloatProperty* TraceRadiusProperty = FindFProperty<FFloatProperty>(Weapon->GetClass(), TEXT("TraceRadius"));
		const float TraceRadius = TraceRadiusProperty ? TraceRadiusProperty->GetPropertyValue_InContainer(Weapon.Get()) : -1.f;
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] weapon=%s hitDamage=%.1f traceRadius=%.1f breachSource=%d breachDamage=%.1f"),
			*Weapon->GetClass()->GetName(), FBreachServerWallProbeAccess::GetHitDamage(*Weapon), TraceRadius,
			Source ? 1 : 0, Source ? Source->BreachDamage : 0.f);

		// 5. 파괴 전에는 두 지점 모두 벽에 막혀야 한다.
		FHitResult HoleHit;
		const bool bHoleBlocked = TraceBlockedByWall(HoleStart, HoleHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] before hole: blocked=%d %s"), bHoleBlocked ? 1 : 0, *DescribeHit(HoleHit));
		FHitResult IntactHit;
		const bool bIntactBlocked = TraceBlockedByWall(IntactStart, IntactHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] before intact: blocked=%d %s"), bIntactBlocked ? 1 : 0, *DescribeHit(IntactHit));
		if (!bHoleBlocked || !bIntactBlocked)
		{
			Finish(false, TEXT("the wall did not block both shots before damage"));
			return false;
		}

		FirstShotTime = FPlatformTime::Seconds();
		FireAtHole();
		return true;
	}

	bool FServerWallProbe::Tick()
	{
		if (!World.IsValid() || !Wall.IsValid() || !Weapon.IsValid())
		{
			Finish(false, TEXT("the world or a probe actor went away"));
			return false;
		}
		LogProxyChange();

		const double Now = FPlatformTime::Seconds();
		if (Stage == EStage::Firing)
		{
			FHitResult Hit;
			if (!TraceBlockedByWall(HoleStart, Hit))
			{
				Stage = EStage::Settling;
				OpenedTime = Now;
				UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] hole opened after shot %d (%.2fs after it, %.2fs after the first): %s"),
					Shots, Now - LastShotTime, Now - FirstShotTime, *DescribeHit(Hit));
				return true;
			}
			if (Now - LastShotTime < ShotWaitSeconds)
			{
				return true;
			}
			if (Shots >= MaxShots)
			{
				Finish(false, FString::Printf(TEXT("still blocked after %d shots: %s"), Shots, *DescribeHit(Hit)));
				return false;
			}
			FireAtHole();
			return true;
		}

		if (Now - OpenedTime < SettleSeconds)
		{
			return true;
		}

		// 최종 판정: 구멍 자리는 통과하고 손상되지 않은 옆은 여전히 막혀야 한다.
		FHitResult HoleHit;
		const bool bHoleBlocked = TraceBlockedByWall(HoleStart, HoleHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] after hole: blocked=%d %s"), bHoleBlocked ? 1 : 0, *DescribeHit(HoleHit));
		FHitResult IntactHit;
		const bool bIntactBlocked = TraceBlockedByWall(IntactStart, IntactHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] after intact: blocked=%d %s"), bIntactBlocked ? 1 : 0, *DescribeHit(IntactHit));
		Finish(!bHoleBlocked && bIntactBlocked, FString::Printf(TEXT("hole blocked=%d, intact blocked=%d"), bHoleBlocked ? 1 : 0, bIntactBlocked ? 1 : 0));
		return false;
	}

	bool FServerWallProbe::TraceBlockedByWall(const FVector& Start, FHitResult& OutHit) const
	{
		OutHit = FHitResult();
		if (!Weapon.IsValid())
		{
			return false;
		}
		FBreachServerWallProbeAccess::FireShot(*Weapon, OutHit, Start, ShotDirection);
		return OutHit.bBlockingHit && OutHit.GetActor() == Wall.Get();
	}

	void FServerWallProbe::FireAtHole()
	{
		check(Weapon.IsValid());

		// 게임과 같이 판정에 막힌 결과만 서버 피격으로 넘긴다.
		FHitResult Hit;
		FBreachServerWallProbeAccess::FireShot(*Weapon, Hit, HoleStart, ShotDirection);
		FBreachServerWallProbeAccess::NotifyHit(*Weapon, Hit, ShotDirection);
		++Shots;
		LastShotTime = FPlatformTime::Seconds();
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] shot %d: %s"), Shots, *DescribeHit(Hit));
	}

	void FServerWallProbe::LogProxyChange()
	{
		bool bRegistered = false;
		TInlineComponentArray<UBreachSurfaceProxy*> Proxies(Wall.Get());
		for (const UBreachSurfaceProxy* Proxy : Proxies)
		{
			bRegistered |= Proxy->IsRegistered();
		}
		if (bRegistered == bProxyRegistered)
		{
			return;
		}

		bProxyRegistered = bRegistered;
		const int32 OriginalCollision = Surface.IsValid() ? static_cast<int32>(Surface->GetCollisionEnabled()) : -1;
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] surface proxy registered=%d originalCollision=%d after shot %d (%.2fs after the first)"),
			bRegistered ? 1 : 0, OriginalCollision, Shots, FPlatformTime::Seconds() - FirstShotTime);
	}

	void FServerWallProbe::Finish(bool bPassed, const FString& Reason)
	{
		if (bPassed)
		{
			UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] RESULT=PASS shots=%d proxy=%d (%s)"), Shots, bProxyRegistered ? 1 : 0, *Reason);
		}
		else
		{
			UE_LOG(LogBreachTest, Error, TEXT("[ServerWallProbe] RESULT=FAIL shots=%d proxy=%d (%s)"), Shots, bProxyRegistered ? 1 : 0, *Reason);
		}
		if (Holder.IsValid())
		{
			Holder->Destroy();
		}
		FPlatformMisc::RequestExitWithStatus(false, bPassed ? 0 : 1, TEXT("BreachServerWallProbe"));
	}

	TSharedPtr<FServerWallProbe> ActiveProbe;

	void StartServerWallProbe(const TArray<FString>& Args, UWorld* World)
	{
		if (ActiveProbe.IsValid())
		{
			UE_LOG(LogBreachTest, Warning, TEXT("[ServerWallProbe] already running"));
			return;
		}
		if (!World || !World->IsGameWorld())
		{
			UE_LOG(LogBreachTest, Error, TEXT("[ServerWallProbe] RESULT=FAIL (no game world)"));
			FPlatformMisc::RequestExitWithStatus(false, 1, TEXT("BreachServerWallProbe"));
			return;
		}

		const TSharedRef<FServerWallProbe> Probe = MakeShared<FServerWallProbe>();
		if (!Probe->Start(*World, Args))
		{
			return;
		}
		ActiveProbe = Probe;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			const bool bContinue = ActiveProbe.IsValid() && ActiveProbe->Tick();
			if (!bContinue)
			{
				ActiveProbe.Reset();
			}
			return bContinue;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs GServerWallProbeCommand(
		TEXT("BreachTest.ServerWallProbe"),
		TEXT("Test only: breaches one wall through the pistol's server hit path, compares shot traces before and after, then exits (0 = pass). Optional argument: wall actor name."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartServerWallProbe));
}

#endif
