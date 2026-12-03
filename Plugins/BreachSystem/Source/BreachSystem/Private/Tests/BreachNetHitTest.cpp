#include "Components/BreachableSurfaceComponent.h"
#include "Components/BreachSourceComponent.h"
#include "Data/BreachSurfaceMaterial.h"
#include "Data/BreachSystemSettings.h"
#include "Engine/DamageEvents.h"
#include "Engine/World.h"
#include "GameFramework/Actor.h"
#include "Misc/AutomationTest.h"
#include "BreachSyncBreachGuard.h"
#include "BreachAsyncBreachTestUtils.h"

// 테스트 전용: 서버가 쌓은 피격 기록을 다른 벽에 다시 적용하면 서버와 같은 표면이 나오는지 검증한다.
// 접속 중인 클라이언트는 기록을 나눠 받고, 늦게 들어온 클라이언트는 한 번에 받는다.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
struct FBreachNetHitTestAccess
{
	// 테스트 전용: 복제가 하는 일처럼 서버 기록의 앞부분을 옮기고 OnRep을 부른다.
	static void Receive(const UBreachableSurfaceComponent* Server, UBreachableSurfaceComponent* Client, int32 HitCount, bool bWithSources)
	{
		check(Server);
		check(Client);
		if (bWithSources)
		{
			Client->HitSources = Server->HitSources;
		}
		Client->HitLog = TArray<FBreachNetHit>(Server->HitLog.GetData(), FMath::Min(HitCount, Server->HitLog.Num()));
		Client->OnRep_HitLog();
	}

	static int32 LogNum(const UBreachableSurfaceComponent* Surface)
	{
		check(Surface);
		return Surface->HitLog.Num();
	}

	static int32 SourceNum(const UBreachableSurfaceComponent* Surface)
	{
		check(Surface);
		return Surface->HitSources.Num();
	}

	static int32 Applied(const UBreachableSurfaceComponent* Surface)
	{
		check(Surface);
		return Surface->AppliedHitCount;
	}

	// 남은 표면의 외곽과 구멍 정점을 순서대로 모은다. 같은 비트여야 같은 구멍이다.
	static TArray<FVector2d> Outline(const UBreachableSurfaceComponent* Surface)
	{
		check(Surface);
		TArray<FVector2d> Points;
		for (const UE::Geometry::FGeneralPolygon2d& Region : Surface->Model.SurfaceState.RemainingRegions)
		{
			Points.Append(Region.GetOuter().GetVertices());
			for (const UE::Geometry::FPolygon2d& Hole : Region.GetHoles())
			{
				Points.Append(Hole.GetVertices());
			}
		}
		return Points;
	}
};

namespace BreachNetHitTest
{
	// 원점의 정육면체 벽과 누적 파손 재질. 서버 쪽은 무기로 쏘고, 클라이언트 쪽은 기록만 받는다.
	struct FWall
	{
		UStaticMesh* Cube = nullptr;
		UWorld* World = nullptr;
		UBreachSurfaceMaterial* Material = nullptr;
		AActor* Wall = nullptr;
		UBreachableSurfaceComponent* Surface = nullptr;
		AActor* Weapon = nullptr;
		UBreachSourceComponent* Source = nullptr;

		FWall()
		{
			Cube = LoadObject<UStaticMesh>(nullptr, TEXT("/Engine/BasicShapes/Cube.Cube"));
			World = UWorld::CreateWorld(EWorldType::Game, false);
			check(Cube);
			check(World);
			Material = NewObject<UBreachSurfaceMaterial>(World);
			Material->Accumulation.bEnabled = true;

			Wall = World->SpawnActor<AActor>();
			Surface = NewObject<UBreachableSurfaceComponent>(Wall);
			Wall->SetRootComponent(Surface);
			Surface->SetStaticMesh(Cube);
			Surface->SetSurfaceMaterial(Material);
			Surface->RegisterComponent();

			// 0이 아닌 시드: 같은 설정이면 어느 기계에서나 같은 윤곽이 나온다.
			Weapon = World->SpawnActor<AActor>();
			Source = NewObject<UBreachSourceComponent>(Weapon);
			Source->RegisterComponent();
			Source->BindCircle(5.f, 16, 1.f, 7);
			Source->BreachDamage = .4f;
		}

		~FWall()
		{
			World->DestroyWorld(false);
		}

		void Hit(double X, double Z) const
		{
			FPointDamageEvent Damage;
			Damage.HitInfo = FHitResult(Wall, Surface, FVector(X, -50, Z), -FVector::YAxisVector);
			Damage.ShotDirection = FVector::YAxisVector;
			Surface->HandleBreachDamage(Surface, Damage, Weapon, 1.f);
		}
	};

	// 앞의 세 발은 누적 파손 하나로, 뒤의 발은 무기를 바꾼 총알 구멍으로 끝난다.
	const FVector2d CircleShots[] = {{-12, 0}, {0, 0}, {12, 0}, {35, 30}};
	const FVector2d BoxShots[] = {{-35, -30}, {0, 35}, {30, -25}};
}

IMPLEMENT_SIMPLE_AUTOMATION_TEST(FBreachNetHitReplayTest, "BreachSystem.Net.HitLogReplay", EAutomationTestFlags::EditorContext | EAutomationTestFlags::EngineFilter)
bool FBreachNetHitReplayTest::RunTest(const FString& Parameters)
{
	using namespace BreachNetHitTest;
	TGuardValue<bool> Async(GetMutableDefault<UBreachSystemSettings>()->bAsyncBreach, true);

	// 서버는 한 발씩 그 자리에서 반영하고, 중간에 무기 커터를 바꾼다.
	FWall Server;
	for (const FVector2d& Shot : CircleShots)
	{
		const FBreachSyncBreachGuard SyncBreach;
		Server.Hit(Shot.X, Shot.Y);
	}
	Server.Source->BindBox(FVector2D(8, 4), 1.f, 4, .5f, 11);
	for (const FVector2d& Shot : BoxShots)
	{
		const FBreachSyncBreachGuard SyncBreach;
		Server.Hit(Shot.X, Shot.Y);
	}
	const int32 HitCount = UE_ARRAY_COUNT(CircleShots) + UE_ARRAY_COUNT(BoxShots);
	TestEqual(TEXT("Every hit is recorded"), FBreachNetHitTestAccess::LogNum(Server.Surface), HitCount);
	TestEqual(TEXT("Each weapon setting is one source"), FBreachNetHitTestAccess::SourceNum(Server.Surface), 2);
	TestTrue(TEXT("The hits cut the wall"), FBreachAsyncBreachTestAccess::RemainingArea(Server.Surface) < 100 * 100 - 1);
	const TArray<FVector2d> ServerOutline = FBreachNetHitTestAccess::Outline(Server.Surface);

	// 접속해 있던 클라이언트: 기록이 여러 번에 나뉘어 오고, 커터 목록이 기록보다 늦게 올 수도 있다.
	{
		FWall Client;
		FBreachNetHitTestAccess::Receive(Server.Surface, Client.Surface, 2, false);
		TestEqual(TEXT("Hits wait until their sources arrive"), FBreachNetHitTestAccess::Applied(Client.Surface), 0);
		FBreachNetHitTestAccess::Receive(Server.Surface, Client.Surface, 2, true);
		TestEqual(TEXT("Arrived sources release the waiting hits"), FBreachNetHitTestAccess::Applied(Client.Surface), 2);
		FBreachNetHitTestAccess::Receive(Server.Surface, Client.Surface, HitCount, true);
		TestEqual(TEXT("Later hits are applied once"), FBreachNetHitTestAccess::Applied(Client.Surface), HitCount);
		if (TestTrue(TEXT("Client jobs finish"), FBreachAsyncBreachTestAccess::Wait(Client.Surface)))
		{
			TestTrue(TEXT("Connected client has the same outline bit for bit"), FBreachNetHitTestAccess::Outline(Client.Surface) == ServerOutline);
			TestEqual(TEXT("Connected client keeps the same accumulation"), Client.Surface->GetAccumulatedHitCount(), Server.Surface->GetAccumulatedHitCount());
		}
	}

	// 늦게 들어온 클라이언트: 전체 기록을 한 번에 받아 작업 하나로 처리한다.
	{
		FWall Late;
		FBreachNetHitTestAccess::Receive(Server.Surface, Late.Surface, HitCount, true);
		if (TestTrue(TEXT("Late client job finishes"), FBreachAsyncBreachTestAccess::Wait(Late.Surface)))
		{
			TestTrue(TEXT("Late client has the same outline bit for bit"), FBreachNetHitTestAccess::Outline(Late.Surface) == ServerOutline);
			TestEqual(TEXT("Late client keeps the same accumulation"), Late.Surface->GetAccumulatedHitCount(), Server.Surface->GetAccumulatedHitCount());
		}
	}

	// 클라이언트 벽은 직접 받은 피해로 자르지 않는다. 서버 기록만 따른다.
	{
		FWall Client;
		Client.Wall->SetRole(ROLE_SimulatedProxy);
		Client.Hit(0, 0);
		TestFalse(TEXT("A client wall ignores local damage"), FBreachAsyncBreachTestAccess::HasProxy(Client.Surface));
		TestEqual(TEXT("A client wall records nothing"), FBreachNetHitTestAccess::LogNum(Client.Surface), 0);
	}
	return !HasAnyErrors();
}
#endif
