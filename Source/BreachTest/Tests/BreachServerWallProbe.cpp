// 테스트 전용: 데디케이티드 서버에서 벽 하나를 게임의 피격 경로로 뚫고, 같은 사격 판정으로 통과 여부를 확인한다.
// 클라이언트 프로브는 서버가 보낸 피격 기록으로 같은 구멍이 났는지 확인한다. 양쪽이 남기는 표면 지문이 같으면 같은 구멍이다.
// 에디터 자동화 테스트로는 서버 쿠킹 결과(렌더 데이터가 빠진 원본 등)와 실제 복제를 재현할 수 없어서 프로세스로 띄워 확인한다.
// 실행(서버): BreachTestServer.exe 또는 UnrealEditor-Cmd.exe BreachTest.uproject /Game/Level/LV_Test -server -ExecCmds="BreachTest.ServerWallProbe [벽 액터 이름]"
//   -BreachProbeClients=N: 클라이언트 N명이 붙을 때까지 기다렸다가 쏜다. -BreachProbeDelay=초: 접속 뒤 쏘기 전에 기다린다.
//   -BreachProbeExtraShots=N: 구멍이 열린 뒤 위아래로 N발 더 쏜다. -BreachProbeLinger=초: 판정 뒤 늦은 접속을 위해 더 켜 둔다.
//   -BreachProbeReset: 다 쏜 뒤 ResetSurface로 벽을 되돌리고 구멍 자리와 위쪽을 다시 쏜다. 클라이언트도 되돌린 뒤의 벽과 같아야 한다.
// 실행(클라이언트): BreachTestClient.exe 127.0.0.1 또는 UnrealEditor-Cmd.exe BreachTest.uproject 127.0.0.1 -game -ExecCmds="BreachTest.ClientWallProbe [벽 액터 이름]"
// 쿠킹된 서버와 클라이언트에서도 돌아야 하므로 개발용 빌드 전부에 넣는다. Shipping에는 들어가지 않는다.

#include "CoreMinimal.h"

#if WITH_DEV_AUTOMATION_TESTS

#include "BreachTest.h"
#include "ShooterWeapon.h"
#include "ShooterCharacter.h"
#include "Components/BreachableSurfaceComponent.h"
#include "Components/BreachSourceComponent.h"
#include "Components/BreachSurfaceProxy.h"
#include "Data/BreachSurfaceMaterial.h"
#include "Containers/Ticker.h"
#include "DynamicMesh/DynamicMesh3.h"
#include "DynamicMesh/DynamicMeshAttributeSet.h"
#include "Engine/Engine.h"
#include "Engine/StaticMesh.h"
#include "Engine/World.h"
#include "EngineUtils.h"
#include "GameFramework/GameModeBase.h"
#include "GameFramework/Pawn.h"
#include "HAL/IConsoleManager.h"
#include "Misc/CommandLine.h"
#include "Misc/Crc.h"
#include "Misc/Parse.h"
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

/** 테스트 전용: 서버와 클라이언트가 같은 구멍을 가졌는지 비교할 표면 상태를 읽는다. */
struct FBreachWallProbeSurfaceAccess
{
	// 남은 표면의 외곽·구멍 정점 비트의 CRC. 서버와 클라이언트가 같으면 같은 구멍이다.
	static uint32 Fingerprint(const UBreachableSurfaceComponent& Surface, int32& OutVertices)
	{
		uint32 Crc = 0;
		OutVertices = 0;
		for (const UE::Geometry::FGeneralPolygon2d& Region : Surface.Model.SurfaceState.RemainingRegions)
		{
			const TArray<FVector2d>& Outer = Region.GetOuter().GetVertices();
			Crc = FCrc::MemCrc32(Outer.GetData(), Outer.Num() * sizeof(FVector2d), Crc);
			OutVertices += Outer.Num();
			for (const UE::Geometry::FPolygon2d& Hole : Region.GetHoles())
			{
				const TArray<FVector2d>& Points = Hole.GetVertices();
				Crc = FCrc::MemCrc32(Points.GetData(), Points.Num() * sizeof(FVector2d), Crc);
				OutVertices += Points.Num();
			}
		}
		return Crc;
	}

	static int32 AppliedHits(const UBreachableSurfaceComponent& Surface)
	{
		return Surface.AppliedHitCount;
	}

	static int32 Resets(const UBreachableSurfaceComponent& Surface)
	{
		return Surface.AppliedResetCount;
	}

	// 테스트 전용: 게임이 BP에서 부르는 것처럼 서버 벽을 되돌린다.
	static bool Reset(UBreachableSurfaceComponent& Surface)
	{
		return Surface.ResetSurface();
	}

	static bool IsBusy(const UBreachableSurfaceComponent& Surface)
	{
		return Surface.BreachJob.IsValid() || Surface.PendingBreachJob.IsValid();
	}

	// 그리기용 결과(Deco 컴포넌트, Proxy 메시 UV)가 있는지. 데디 서버는 둘 다 없어야 한다.
	// 메시 속성을 켜면 빈 UV 층이 기본으로 하나 생기므로, 층 수가 아니라 채워진 UV 원소 수를 본다.
	static void DisplayState(const UBreachableSurfaceComponent& Surface, bool& bOutDeco, int32& OutUVElements)
	{
		// Deco 컴포넌트 헤더는 플러그인 Private이라 타입을 모른다. 있는지만 본다.
		bOutDeco = static_cast<bool>(Surface.Decorations);
		OutUVElements = 0;
		if (IsValid(Surface.SurfaceProxy))
		{
			const UE::Geometry::FDynamicMesh3* Mesh = Surface.SurfaceProxy->GetMesh();
			if (Mesh && Mesh->HasAttributes() && Mesh->Attributes()->NumUVLayers() > 0)
			{
				OutUVElements = Mesh->Attributes()->PrimaryUV()->ElementCount();
			}
		}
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
	// 구멍이 열린 뒤 더 쏘는 발 사이 간격. 클라이언트가 기록을 여러 번에 나눠 받게 한다.
	constexpr double ExtraShotSeconds = 0.3;
	constexpr int32 MaxShots = 30;
	// 클라이언트가 접속하고, 피격 기록을 받아 반영할 때까지 기다리는 한도
	constexpr double ClientTimeoutSeconds = 120.0;
	// 마지막 기록을 적용한 뒤 이만큼 새 기록이 없고 계산도 끝났으면 서버가 쏘기를 마친 것으로 본다.
	constexpr double ClientQuietSeconds = 3.0;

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

	/** 인자로 이름을 받거나, 없으면 이름순 첫 파괴 가능 벽이다. */
	AActor* FindWall(UWorld& World, const TArray<FString>& Args, const TCHAR* Tag)
	{
		TArray<AActor*> Walls;
		for (TActorIterator<AActor> It(&World); It; ++It)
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
			UE_LOG(LogBreachTest, Display, TEXT("[%s] breachable actor: %s"), Tag, *Candidate->GetName());
			if (!Target && (Args.IsEmpty() || Candidate->GetName() == Args[0]))
			{
				Target = Candidate;
			}
		}
		return Target;
	}

	/** 앞면(로컬 -Y) 중앙과 옆 지점에서 +Y로 쏘는 시작점. 브리칭의 앞면 판정과 같은 기준이다. */
	bool MakeShotPoints(const UBreachableSurfaceComponent& Surface, FVector& OutDirection, FVector& OutHoleStart, FVector& OutIntactStart, const TCHAR* Tag)
	{
		const UStaticMesh* Mesh = Surface.GetStaticMesh();
		if (!Mesh)
		{
			return false;
		}

		const FBoxSphereBounds LocalBounds = Mesh->GetBounds();
		const FVector Center = LocalBounds.Origin;
		const FVector Extent = LocalBounds.BoxExtent;
		const FTransform& Transform = Surface.GetComponentTransform();
		const double FrontY = Center.Y - Extent.Y;
		OutDirection = Transform.TransformVectorNoScale(FVector::YAxisVector).GetSafeNormal();
		const FVector HolePoint = Transform.TransformPosition(FVector(Center.X, FrontY, Center.Z));
		const FVector IntactPoint = Transform.TransformPosition(FVector(Center.X + Extent.X * IntactOffsetRatio, FrontY, Center.Z));
		OutHoleStart = HolePoint - OutDirection * StartDistanceCm;
		OutIntactStart = IntactPoint - OutDirection * StartDistanceCm;
		UE_LOG(LogBreachTest, Display, TEXT("[%s] wallSize=%s direction=%s holePoint=%s intactPoint=%s separation=%.1f"),
			Tag, *(Extent * 2 * Transform.GetScale3D().GetAbs()).ToString(), *OutDirection.ToString(), *HolePoint.ToString(),
			*IntactPoint.ToString(), FVector::Dist(HolePoint, IntactPoint));
		return true;
	}

	void LogFingerprint(const UBreachableSurfaceComponent& Surface, const TCHAR* Tag)
	{
		int32 Vertices = 0;
		const uint32 Crc = FBreachWallProbeSurfaceAccess::Fingerprint(Surface, Vertices);
		bool bDeco = false;
		int32 UVElements = 0;
		FBreachWallProbeSurfaceAccess::DisplayState(Surface, bDeco, UVElements);
		UE_LOG(LogBreachTest, Display, TEXT("[%s] surface fingerprint=0x%08x vertices=%d appliedHits=%d resets=%d deco=%d uvElements=%d"),
			Tag, Crc, Vertices, FBreachWallProbeSurfaceAccess::AppliedHits(Surface), FBreachWallProbeSurfaceAccess::Resets(Surface), bDeco ? 1 : 0, UVElements);
	}

	class FServerWallProbe
	{
	public:
		/** 대상 벽과 사격 지점을 정하고 무기를 준비한다. 기다릴 클라이언트가 없으면 바로 첫 발까지 쏜다. 실패하면 종료를 요청하고 false다. */
		bool Start(UWorld& InWorld, const TArray<FString>& Args);
		/** 클라이언트를 기다리고, 구멍이 열릴 때까지 쏘고, 열리면 잠시 뒤 최종 판정한다. 끝나면 false다. */
		bool Tick();

	private:
		/** 파괴 전 판정을 확인하고 첫 발을 쏜다. */
		bool BeginFiring();
		/** 무기의 사격 판정을 그대로 쓴다. 대상 벽에 막히면 true다. */
		bool TraceBlockedByWall(const FVector& Start, FHitResult& OutHit) const;
		void FireAt(const FVector& Start);
		void LogProxyChange();
		void Finish(bool bPassed, const FString& Reason);

		enum class EStage
		{
			WaitingForClients,
			Firing,
			Settling,
			Lingering,
		};

		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Wall;
		TWeakObjectPtr<UBreachableSurfaceComponent> Surface;
		TWeakObjectPtr<AShooterCharacter> Holder;
		TWeakObjectPtr<AShooterWeapon> Weapon;
		FVector ShotDirection = FVector::ZeroVector;
		FVector HoleStart = FVector::ZeroVector;
		FVector IntactStart = FVector::ZeroVector;
		TArray<FVector> ExtraStarts;
		EStage Stage = EStage::Firing;
		int32 Shots = 0;
		int32 ExtraShotsFired = 0;
		bool bResetAfterShots = false;
		bool bDidReset = false;
		int32 WaitClients = 0;
		double FireDelaySeconds = 0;
		double LingerSeconds = 0;
		double StartTime = 0;
		double JoinedTime = 0;
		double FirstShotTime = 0;
		double LastShotTime = 0;
		double OpenedTime = 0;
		double FinishedTime = 0;
		int32 ExitCode = 0;
		bool bProxyRegistered = false;
	};

	bool FServerWallProbe::Start(UWorld& InWorld, const TArray<FString>& Args)
	{
		World = &InWorld;
		StartTime = FPlatformTime::Seconds();
		int32 ExtraShots = 0;
		FParse::Value(FCommandLine::Get(), TEXT("BreachProbeClients="), WaitClients);
		FParse::Value(FCommandLine::Get(), TEXT("BreachProbeDelay="), FireDelaySeconds);
		FParse::Value(FCommandLine::Get(), TEXT("BreachProbeExtraShots="), ExtraShots);
		FParse::Value(FCommandLine::Get(), TEXT("BreachProbeLinger="), LingerSeconds);
		bResetAfterShots = FParse::Param(FCommandLine::Get(), TEXT("BreachProbeReset"));
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] start map=%s netMode=%d begunPlay=%d waitClients=%d linger=%.0f"),
			*InWorld.GetMapName(), static_cast<int32>(InWorld.GetNetMode()), InWorld.HasBegunPlay() ? 1 : 0, WaitClients, LingerSeconds);
		if (!InWorld.HasBegunPlay())
		{
			Finish(false, TEXT("world has not begun play"));
			return false;
		}

		// 1. 대상 벽
		AActor* Target = FindWall(InWorld, Args, TEXT("ServerWallProbe"));
		if (!Target)
		{
			Finish(false, TEXT("no matching breachable wall"));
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
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] wall=%s surface=%s mesh=%s surfaceMaterial=%s renderData=%d lods=%d lod0Vertices=%u lod0Indices=%d lod0CpuAccess=%d replicates=%d"),
			*Target->GetName(), *Surface->GetName(), *Mesh->GetPathName(), *GetNameSafe(Surface->GetSurfaceMaterial()),
			RenderData ? 1 : 0, LODCount, LOD0Vertices, LOD0Indices, bLOD0CPUAccess ? 1 : 0, Target->GetIsReplicated() ? 1 : 0);

		// 3. 사격 지점. 더 쏘는 발은 구멍에서 위아래로 번갈아 벌어지며, 옆의 손상되지 않은 지점은 건드리지 않는다.
		MakeShotPoints(*Surface, ShotDirection, HoleStart, IntactStart, TEXT("ServerWallProbe"));
		const FTransform& Transform = Surface->GetComponentTransform();
		const FVector Up = Transform.TransformVectorNoScale(FVector::ZAxisVector).GetSafeNormal();
		const double HalfHeight = Mesh->GetBounds().BoxExtent.Z * FMath::Abs(Transform.GetScale3D().Z);
		for (int32 Index = 0; Index < ExtraShots; ++Index)
		{
			const double Step = HalfHeight * 0.8 * (Index / 2 + 1) / (ExtraShots / 2 + 1);
			ExtraStarts.Add(HoleStart + Up * (Index % 2 == 0 ? Step : -Step));
		}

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

		if (WaitClients > 0)
		{
			Stage = EStage::WaitingForClients;
			return true;
		}
		return BeginFiring();
	}

	bool FServerWallProbe::BeginFiring()
	{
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

		Stage = EStage::Firing;
		FirstShotTime = FPlatformTime::Seconds();
		FireAt(HoleStart);
		return true;
	}

	bool FServerWallProbe::Tick()
	{
		const double Now = FPlatformTime::Seconds();
		if (Stage == EStage::Lingering)
		{
			if (Now - FinishedTime < LingerSeconds)
			{
				return true;
			}
			UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] linger finished, exiting with %d"), ExitCode);
			FPlatformMisc::RequestExitWithStatus(false, ExitCode, TEXT("BreachServerWallProbe"));
			return false;
		}

		if (!World.IsValid() || !Wall.IsValid() || !Weapon.IsValid())
		{
			Finish(false, TEXT("the world or a probe actor went away"));
			return false;
		}

		if (Stage == EStage::WaitingForClients)
		{
			AGameModeBase* GameMode = World->GetAuthGameMode();
			const int32 Players = GameMode ? GameMode->GetNumPlayers() : 0;
			if (Players >= WaitClients)
			{
				// 접속 직후에 쏘면 피격이 첫 복제에 섞여 간다. 접속을 마친 클라이언트가 새 기록을 받는 경로를 보려면 기다린다.
				if (JoinedTime == 0)
				{
					JoinedTime = Now;
					UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] %d client(s) joined after %.1fs; firing in %.1fs"), Players, Now - StartTime, FireDelaySeconds);
				}
				if (Now - JoinedTime < FireDelaySeconds)
				{
					return true;
				}
				return BeginFiring();
			}
			if (Now - StartTime > ClientTimeoutSeconds)
			{
				Finish(false, FString::Printf(TEXT("only %d of %d client(s) joined"), Players, WaitClients));
				return false;
			}
			return true;
		}
		LogProxyChange();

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
			FireAt(HoleStart);
			return true;
		}

		if (ExtraShotsFired < ExtraStarts.Num())
		{
			if (Now - LastShotTime >= ExtraShotSeconds)
			{
				FireAt(ExtraStarts[ExtraShotsFired]);
				++ExtraShotsFired;
				OpenedTime = Now;
			}
			return true;
		}

		if (Now - OpenedTime < SettleSeconds)
		{
			return true;
		}

		// 벽을 되돌린 뒤 구멍 자리와 그 위를 다시 쏜다. 최종 판정은 되돌린 뒤의 벽으로 한다.
		if (bResetAfterShots && !bDidReset)
		{
			LogFingerprint(*Surface, TEXT("ServerWallProbe"));
			const bool bReset = FBreachWallProbeSurfaceAccess::Reset(*Surface);
			bDidReset = true;
			UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] reset the wall (%d); firing again"), bReset ? 1 : 0);
			const FVector Above = ExtraStarts.IsEmpty() ? HoleStart : ExtraStarts[0];
			ExtraStarts = {HoleStart, Above};
			ExtraShotsFired = 0;
			LastShotTime = 0;
			return true;
		}

		// 최종 판정: 구멍 자리는 통과하고 손상되지 않은 옆은 여전히 막혀야 한다.
		FHitResult HoleHit;
		const bool bHoleBlocked = TraceBlockedByWall(HoleStart, HoleHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] after hole: blocked=%d %s"), bHoleBlocked ? 1 : 0, *DescribeHit(HoleHit));
		FHitResult IntactHit;
		const bool bIntactBlocked = TraceBlockedByWall(IntactStart, IntactHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ServerWallProbe] after intact: blocked=%d %s"), bIntactBlocked ? 1 : 0, *DescribeHit(IntactHit));
		LogFingerprint(*Surface, TEXT("ServerWallProbe"));
		Finish(!bHoleBlocked && bIntactBlocked, FString::Printf(TEXT("hole blocked=%d, intact blocked=%d"), bHoleBlocked ? 1 : 0, bIntactBlocked ? 1 : 0));
		return Stage == EStage::Lingering;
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

	void FServerWallProbe::FireAt(const FVector& Start)
	{
		check(Weapon.IsValid());

		// 게임과 같이 판정에 막힌 결과만 서버 피격으로 넘긴다.
		FHitResult Hit;
		FBreachServerWallProbeAccess::FireShot(*Weapon, Hit, Start, ShotDirection);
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

		ExitCode = bPassed ? 0 : 1;
		if (LingerSeconds > 0)
		{
			// 늦게 들어오는 클라이언트가 전체 기록을 받아 가도록 서버를 더 켜 둔다.
			Stage = EStage::Lingering;
			FinishedTime = FPlatformTime::Seconds();
			return;
		}
		FPlatformMisc::RequestExitWithStatus(false, ExitCode, TEXT("BreachServerWallProbe"));
	}

	/** 서버가 보낸 피격 기록을 다 적용할 때까지 기다린 뒤, 구멍과 옆 지점을 트레이스하고 표면 지문을 남긴다. */
	class FClientWallProbe
	{
	public:
		explicit FClientWallProbe(const TArray<FString>& InArgs)
			: Args(InArgs)
			, StartTime(FPlatformTime::Seconds())
		{
		}

		/** 끝나면 종료를 요청하고 false다. */
		bool Tick();

	private:
		/** 서버 맵에 들어와 BeginPlay까지 끝난 클라이언트 월드. 접속 전에는 없다. */
		static UWorld* FindClientWorld();
		/** 대상 벽에 막히면 true다. 폰은 무시해 벽만 본다. */
		bool TraceBlockedByWall(const FVector& Start, FHitResult& OutHit) const;
		void Finish(bool bPassed, const FString& Reason);

		TArray<FString> Args;
		TWeakObjectPtr<UWorld> World;
		TWeakObjectPtr<AActor> Wall;
		TWeakObjectPtr<UBreachableSurfaceComponent> Surface;
		FVector ShotDirection = FVector::ZeroVector;
		FVector HoleStart = FVector::ZeroVector;
		FVector IntactStart = FVector::ZeroVector;
		double StartTime = 0;
		double JoinedTime = 0;
		double LastChangeTime = 0;
		int32 LastAppliedHits = 0;
	};

	UWorld* FClientWallProbe::FindClientWorld()
	{
		if (!GEngine)
		{
			return nullptr;
		}
		for (const FWorldContext& Context : GEngine->GetWorldContexts())
		{
			UWorld* Candidate = Context.World();
			if (Candidate && Candidate->GetNetMode() == NM_Client && Candidate->HasBegunPlay())
			{
				return Candidate;
			}
		}
		return nullptr;
	}

	bool FClientWallProbe::Tick()
	{
		const double Now = FPlatformTime::Seconds();
		if (Now - StartTime > ClientTimeoutSeconds)
		{
			Finish(false, FString::Printf(TEXT("timed out (joined=%d appliedHits=%d)"), World.IsValid() ? 1 : 0, LastAppliedHits));
			return false;
		}

		// 1. 서버 맵에 접속해 벽을 찾는다.
		if (!World.IsValid())
		{
			UWorld* Candidate = FindClientWorld();
			if (!Candidate)
			{
				return true;
			}
			AActor* Target = FindWall(*Candidate, Args, TEXT("ClientWallProbe"));
			if (!Target)
			{
				Finish(false, TEXT("no matching breachable wall"));
				return false;
			}
			World = Candidate;
			Wall = Target;
			Surface = Target->FindComponentByClass<UBreachableSurfaceComponent>();
			JoinedTime = Now;
			LastChangeTime = Now;
			UE_LOG(LogBreachTest, Display, TEXT("[ClientWallProbe] joined map=%s after %.1fs wall=%s role=%d"),
				*Candidate->GetMapName(), Now - StartTime, *Target->GetName(), static_cast<int32>(Target->GetLocalRole()));
			if (!MakeShotPoints(*Surface, ShotDirection, HoleStart, IntactStart, TEXT("ClientWallProbe")))
			{
				Finish(false, TEXT("the wall has no static mesh"));
				return false;
			}
			return true;
		}
		if (!Wall.IsValid() || !Surface.IsValid())
		{
			Finish(false, TEXT("the wall went away"));
			return false;
		}

		// 2. 받은 기록을 다 적용하고 한동안 새 기록이 없을 때까지 기다린다.
		const int32 Applied = FBreachWallProbeSurfaceAccess::AppliedHits(*Surface);
		if (Applied != LastAppliedHits)
		{
			UE_LOG(LogBreachTest, Display, TEXT("[ClientWallProbe] applied hits %d -> %d (%.2fs after joining)"), LastAppliedHits, Applied, Now - JoinedTime);
			LastAppliedHits = Applied;
			LastChangeTime = Now;
		}
		if (Applied == 0 || FBreachWallProbeSurfaceAccess::IsBusy(*Surface) || Now - LastChangeTime < ClientQuietSeconds)
		{
			return true;
		}

		// 3. 서버와 같은 판정: 구멍 자리는 통과하고 손상되지 않은 옆은 막혀야 한다.
		FHitResult HoleHit;
		const bool bHoleBlocked = TraceBlockedByWall(HoleStart, HoleHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ClientWallProbe] after hole: blocked=%d %s"), bHoleBlocked ? 1 : 0, *DescribeHit(HoleHit));
		FHitResult IntactHit;
		const bool bIntactBlocked = TraceBlockedByWall(IntactStart, IntactHit);
		UE_LOG(LogBreachTest, Display, TEXT("[ClientWallProbe] after intact: blocked=%d %s"), bIntactBlocked ? 1 : 0, *DescribeHit(IntactHit));
		LogFingerprint(*Surface, TEXT("ClientWallProbe"));
		Finish(!bHoleBlocked && bIntactBlocked, FString::Printf(TEXT("hole blocked=%d, intact blocked=%d"), bHoleBlocked ? 1 : 0, bIntactBlocked ? 1 : 0));
		return false;
	}

	bool FClientWallProbe::TraceBlockedByWall(const FVector& Start, FHitResult& OutHit) const
	{
		OutHit = FHitResult();
		if (!World.IsValid())
		{
			return false;
		}

		// 무기와 같은 채널과 Complex 충돌을 쓴다. 접속한 폰이 사이에 서 있어도 벽만 보도록 폰은 무시한다.
		FCollisionQueryParams Params(SCENE_QUERY_STAT(BreachClientWallProbe), true);
		for (TActorIterator<APawn> It(World.Get()); It; ++It)
		{
			Params.AddIgnoredActor(*It);
		}
		World->LineTraceSingleByChannel(OutHit, Start, Start + ShotDirection * StartDistanceCm * 2, ECC_Visibility, Params);
		return OutHit.bBlockingHit && OutHit.GetActor() == Wall.Get();
	}

	void FClientWallProbe::Finish(bool bPassed, const FString& Reason)
	{
		if (bPassed)
		{
			UE_LOG(LogBreachTest, Display, TEXT("[ClientWallProbe] RESULT=PASS appliedHits=%d (%s)"), LastAppliedHits, *Reason);
		}
		else
		{
			UE_LOG(LogBreachTest, Error, TEXT("[ClientWallProbe] RESULT=FAIL appliedHits=%d (%s)"), LastAppliedHits, *Reason);
		}
		FPlatformMisc::RequestExitWithStatus(false, bPassed ? 0 : 1, TEXT("BreachClientWallProbe"));
	}

	TSharedPtr<FServerWallProbe> ActiveServerProbe;
	TSharedPtr<FClientWallProbe> ActiveClientProbe;

	void StartServerWallProbe(const TArray<FString>& Args, UWorld* World)
	{
		if (ActiveServerProbe.IsValid())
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
		ActiveServerProbe = Probe;
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			const bool bContinue = ActiveServerProbe.IsValid() && ActiveServerProbe->Tick();
			if (!bContinue)
			{
				ActiveServerProbe.Reset();
			}
			return bContinue;
		}));
	}

	void StartClientWallProbe(const TArray<FString>& Args)
	{
		if (ActiveClientProbe.IsValid())
		{
			UE_LOG(LogBreachTest, Warning, TEXT("[ClientWallProbe] already running"));
			return;
		}

		// 명령은 접속 전 첫 틱에 실행될 수 있으므로 월드는 틱마다 찾는다.
		ActiveClientProbe = MakeShared<FClientWallProbe>(Args);
		FTSTicker::GetCoreTicker().AddTicker(FTickerDelegate::CreateLambda([](float)
		{
			const bool bContinue = ActiveClientProbe.IsValid() && ActiveClientProbe->Tick();
			if (!bContinue)
			{
				ActiveClientProbe.Reset();
			}
			return bContinue;
		}));
	}

	FAutoConsoleCommandWithWorldAndArgs GServerWallProbeCommand(
		TEXT("BreachTest.ServerWallProbe"),
		TEXT("Test only: breaches one wall through the pistol's server hit path, compares shot traces before and after, then exits (0 = pass). Optional argument: wall actor name. -BreachProbeClients=N waits for N clients; -BreachProbeLinger=S stays up S seconds after the result."),
		FConsoleCommandWithWorldAndArgsDelegate::CreateStatic(&StartServerWallProbe));

	FAutoConsoleCommand GClientWallProbeCommand(
		TEXT("BreachTest.ClientWallProbe"),
		TEXT("Test only: on a client, waits for the server's breach hits, checks the hole and an intact point with traces, logs the surface fingerprint, then exits (0 = pass). Optional argument: wall actor name."),
		FConsoleCommandWithArgsDelegate::CreateStatic(&StartClientWallProbe));
}

#endif
