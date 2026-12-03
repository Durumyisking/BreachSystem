// Fill out your copyright notice in the Description page of Project Settings.

#pragma once

#include "CoreMinimal.h"
#include "Components/StaticMeshComponent.h"
#include "Geometry/BreachSurfaceTypes.h"
#include "Geometry/BreachDamageAccumulator.h"
#include "Geometry/BreachAccumulationShape.h"
#include "Geometry/BreachCellGrid.h"
#include "Data/BreachDecorationOptions.h"
#include "Geometry/BreachSurfaceUV.h"
#include "Geometry/BreachSurfaceSourceData.h"
#include "Data/BreachNetHit.h"
#include "Components/BreachSimpleCollisionQueue.h"
#include "BreachableSurfaceComponent.generated.h"


class UBreachSurfaceProxy;
class UBreachSimpleProxy;
class UBreachDecorationComponent;
class UBreachSurfaceMaterial;
class UBreachSourceComponent;
class UMaterialInstanceDynamic;
struct FBreachJob;
struct FBreachHitInput;
struct FBreachHitResult;
struct FBreachDecorationWork;
class FBreachSurfaceWork;
namespace UE::Geometry { class FDynamicMesh3; }

DECLARE_DYNAMIC_MULTICAST_DELEGATE_TwoParams(FOnBreachedDelegate, const FHitResult&, HitInfo, UPrimitiveComponent*, BreachedMesh);

/** 원본 StaticMesh 또는 입력한 치수로 초기화하는 사각형 파괴 표면. */
UCLASS(ClassGroup=(Breach), meta=(BlueprintSpawnableComponent))
class BREACHSYSTEM_API UBreachableSurfaceComponent : public UStaticMeshComponent
{
	GENERATED_BODY()

public:
	// Functions

	/** Tick을 끄고 기본 충돌 프로필을 BlockAll로 설정한다. */
	UBreachableSurfaceComponent();

#if WITH_EDITOR
	/** 원본 표시 캐시를 무효화한다. */
	virtual void PostEditChangeProperty(FPropertyChangedEvent& PropertyChangedEvent) override;
	/** 저장 직전에 원본 메시에서 표면 원본을 읽어 CookedSource에 담는다. */
	virtual void PreSave(FObjectPreSaveContext ObjectSaveContext) override;
	/** 원본 메시가 바뀌면 증분 쿠킹이 이 컴포넌트를 다시 저장하도록 의존성을 알린다. */
	virtual void OnCookEvent(UE::Cook::ECookEvent CookEvent, UE::Cook::FCookEventContext& CookContext) override;
#endif

	/** 원본 컴포넌트가 파괴될 때 표시·이동 충돌 프록시도 정리한다. */
	virtual void OnComponentDestroyed(bool bDestroyingHierarchy) override;
	virtual void OnUnregister() override;
	virtual void OnRegister() override;
	/** 피격 기록만 복제한다. 표시·충돌은 각 기계가 기록으로 만든다. */
	virtual void GetLifetimeReplicatedProps(TArray<FLifetimeProperty>& OutLifetimeProps) const override;

	//UFUNCTION(Server, Reliable)
	/** 원본 StaticMesh로 전달된 피해를 부모 처리 후 공통 브리칭 경로로 넘긴다. */
	virtual void ReceiveComponentDamage(float DamageAmount, const FDamageEvent& DamageEvent, AController* EventInstigator, AActor* DamageCauser) override;

	/**
	 * 원본과 Proxy의 포인트 피해를 처리한다. 누적 파손이 성공하면 총알 구멍을 생략한다.
	 * 표시 메시와 Complex를 반영하고 Simple 비동기 갱신을 요청한 뒤 브리칭 이벤트를 알린다.
	 * 이미 Proxy로 표시 중인 표면을 바꾸지 않은 피격은 아무것도 갱신하지 않고 이벤트도 알리지 않는다.
	 * 권한이 있는 쪽(서버나 혼자 하는 게임)만 처리하며, 피격을 HitLog에 기록해 클라이언트가 같은 순서로 다시 적용하게 한다.
	 */
	void HandleBreachDamage(UPrimitiveComponent* HitComponent, const FDamageEvent& DamageEvent, AActor* DamageCauser, float DamageAmount);

	/**
	 * 표면 로컬 XZ의 단순 다각형을 빼고, 원본 경계와 변을 공유하지 않는 분리 영역도 제거한다.
	 * 삼각분할·입체 메시·UV·충돌을 갱신한다. 실패 시 기존 표면을 유지하며, true가 실제 면적 감소를 뜻하지는 않는다.
	 * 테스트 전용 도구: 정해진 모양을 바로 잘라 충돌·Deco·Proxy 동작을 검사할 때 쓴다.
	 * 피격 기록(HitLog)을 거치지 않아 네트워크 게임에서 클라이언트에 동기화되지 않으므로 게임 코드에서 쓰지 않는다.
	 */
	bool ApplyCutterPolygon(const UE::Geometry::FPolygon2d& Cutter, EBreachSurfaceSide Side = EBreachSurfaceSide::Front);

#if WITH_EDITOR
	/** 실제 격자와 원본 경계를 조회한다. Proxy 생성이나 표면 변경은 하지 않는다. */
	bool GetCellGridForDebug(FBreachCellGrid& OutGrid, UE::Geometry::FAxisAlignedBox2d& OutLocalBounds, FVector2d& OutDepthRange) const;
#endif

protected:
	 /** 원본을 읽고 표면 상태와 미등록 Proxy를 준비한다. 메시와 충돌은 아직 반영하지 않는다. */
	bool CreateSurfaceProxy();

	/**
	 * 벽을 처음 상태로 되돌리고 클라이언트에도 똑같이 되돌리게 한다. 피격 기록을 비우고 리셋 번호를 올린다.
	 * 복제되는 벽은 서버(권한이 있는 쪽)만 되돌릴 수 있다. 클라이언트에서 부르면 아무것도 하지 않고 false다.
	 */
	UFUNCTION(BlueprintCallable, Category="Breach")
	bool ResetSurface();

#if WITH_EDITOR
	/** 남은 표면 영역의 외곽선은 녹색, 구멍 경계는 빨간색으로 월드에 표시한다. */
	void DebugDrawSurface();
#endif

private:
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
	// 테스트 전용: 기존 동기 충돌 질의 테스트가 실제 작업 완료를 기다릴 수 있게 한다.
	friend struct FBreachSimpleAsyncTestAccess;
	// 테스트 전용: 일괄 절단의 원자성과 재질별 누적 경로를 검증한다.
	friend struct FBreachPatternSurfaceTestAccess;
	// 테스트 전용: 비동기 브리칭의 대기·반영 순서와 수명 무효화를 검증한다.
	friend struct FBreachAsyncBreachTestAccess;
	// 테스트 전용: 피격 기록을 다른 벽에 다시 적용한 결과가 서버와 같은지 검증한다.
	friend struct FBreachNetHitTestAccess;
#endif
#if WITH_DEV_AUTOMATION_TESTS
	// 테스트 전용: 실제 서버·클라이언트 프로세스의 벽 프로브(BreachTest 모듈)가 표면 지문과 적용한 기록 수를 읽는다.
	// 쿠킹된 개발용 서버에서도 돌아야 해서 WITH_EDITOR로 막지 않는다. friend 선언은 실행 비용이 없다.
	friend struct FBreachWallProbeSurfaceAccess;
#endif
	/**
	 * 절단 결과를 계산한다. 성공한 표면 상태와 노멀·UV가 없는 메시만 보관하고 실제 반영은 미룬다.
	 * 이미 Proxy로 표시 중인 표면에서 면적이 줄지 않은 절단은 true를 돌려주되 bOutChanged가 false이며, 표면·충돌·Deco 상태를 건드리지 않는다.
	 * 아직 전환하지 않은 표면은 효과 없는 절단도 bOutChanged가 true여서 Proxy 표시로 전환된다.
	 */
	bool CutRegions(TConstArrayView<UE::Geometry::FGeneralPolygon2d> Cutters, UE::Geometry::FDynamicMesh3& OutMesh, bool& bOutChanged);

	/**
	 * 계산에 쓸 표면 상태를 넘긴다. bCopy가 false면 상태를 옮겨 오므로 RestoreWork 전까지 표면은 그 상태를 읽지 않는다.
	 * 작업 스레드로 보낼 때는 복사해서, 반영 전에도 게임 스레드가 마지막으로 반영된 상태를 읽을 수 있게 한다.
	 */
	FBreachSurfaceWork TakeWork(bool bCopy = false);
	/**
	 * 계산이 끝난 상태를 돌려받는다. bMergeSimpleBuild면 계산하는 동안 끝난 Simple 충돌 결과를 먼저 합친다.
	 * 복사한 작업에만 쓴다. 옮겨 온 작업이면 표면의 Simple 상태가 비어 있어 합칠 것이 없다.
	 */
	void RestoreWork(FBreachSurfaceWork& Work, bool bMergeSimpleBuild = false);
	/** 데디 서버는 그리지 않으므로 Deco와 메시 노멀·UV를 만들지 않는다. 충돌과 표면 상태는 이것들을 읽지 않는다. */
	bool BuildsDisplay() const;

	/**
	 * 피격 기록 하나를 표면에 적용한다. 서버와 클라이언트가 모두 이 함수로만 자른다.
	 * SourceHit은 서버가 받은 원래 트레이스 결과이며, 클라이언트는 기록으로 위치와 면 방향만 채운다. 표면을 준비하지 못하면 false다.
	 */
	bool ApplyNetHit(const FBreachNetHit& Record, const FHitResult* SourceHit);
	/** 같은 설정의 커터 항목을 찾거나 추가한다. 항목이 256개로 가득 차면 INDEX_NONE이다. */
	int32 FindOrAddHitSource(const UBreachSourceComponent& Source);
	/** HitSources 항목으로 준비한 커터를 돌려준다. 처음 쓰면 만든다. */
	UBreachSourceComponent* GetHitCutter(int32 Index);
	UFUNCTION()
	void OnRep_HitLog();
	/**
	 * Proxy와 누적 피해·표면 상태를 비우고, 저장해 둔 원본 StaticMesh의 표시·충돌 상태를 복구한다. 피격 기록은 건드리지 않는다.
	 * 첫 피격이 아무것도 못 잘랐을 때의 되돌리기는 서버와 클라이언트가 각자 같은 계산으로 하므로 이 함수를 직접 쓴다.
	 */
	void RestoreOriginalSurface();

	/** 피격을 대기열에 넣고, 실행 중인 브리칭 작업이 없으면 바로 시작한다. bCreatedProxy는 이 피격이 Proxy를 처음 만들었다는 뜻이다. */
	void EnqueueBreachHit(FBreachHitInput&& Hit, bool bCreatedProxy);
	/** 대기열의 피격을 작업 하나로 묶어 시작한다. 비동기 설정이 꺼져 있거나 bForceSync면 그 자리에서 계산하고 반영한다. */
	void StartBreachJob(bool bForceSync = false);
	/** 끝난 작업을 게임 스레드에서 반영한다. 표면 수명이 바뀐 뒤 도착한 결과는 버린다. */
	void CommitBreachJob(const TSharedPtr<FBreachJob, ESPMode::ThreadSafe>& Job);
	/** 작업이 갱신한 Deco 사본을 표시에 옮긴다. 아직 Deco 컴포넌트가 없으면 만든다. */
	void ApplyDecorationWork(FBreachDecorationWork& Decoration);
	/** 피격 하나가 덜어 낸 면적만큼 재질의 파편을 피격 면 바깥쪽으로 뿌린다. */
	void SpawnHitDebris(const FBreachHitInput& Hit, const FBreachHitResult& Result);
	/** 실행 중인 작업과 대기 중인 피격을 모두 반영할 때까지 기다린다. 동기 API가 순서를 지키기 위해 쓴다. */
	void FlushBreachJobs();
	/** 대기 중인 피격을 버리고 실행 중인 결과가 반영되지 않게 한다. bWait면 실행 중인 계산이 끝날 때까지 기다린다. */
	void InvalidateBreachJobs(bool bWait);

	/** 노멀과 UV를 채운 최종 메시와 충돌을 반영하고, 첫 갱신이면 원본에서 Proxy로 표시와 충돌을 전환한다. */
	bool UpdateMesh(UE::Geometry::FDynamicMesh3&& Mesh, EBreachSurfaceSide Side = EBreachSurfaceSide::Front);

	/** Simple 충돌 대기열에 넘길 현재 표면 값을 만든다. 완료 알림은 표면이 살아 있을 때만 대기열로 돌아온다. */
	FBreachSimpleCollisionQueue::FInput MakeSimpleCollisionInput();

	/**
	 * 현재 StaticMesh의 표면 원본을 구한다. 쿠킹된 빌드는 쿠킹 때 저장한 값을, 그 밖에는 메시를 직접 읽는다.
	 * 쿠킹 뒤 런타임에 바꾼 메시는 저장값이 없으므로 직접 읽으며, 렌더 데이터가 없는 서버에서는 실패한다.
	 */
	bool ReadSource(FBreachSurfaceSource& OutSource) const;

public:
	// Variables

	UPROPERTY(BlueprintAssignable)
	FOnBreachedDelegate OnBreachedDelegate;

private:
	/** 공유 누적 파괴 규칙. 미지정 시 직접 절단만 적용한다. */
	UPROPERTY(EditAnywhere, BlueprintReadWrite, Category="Breach", meta=(AllowPrivateAccess="true"))
	TObjectPtr<UBreachSurfaceMaterial> SurfaceMaterial;

	// 저장 때 원본 StaticMesh에서 읽은 표면 원본. 서버 쿠킹은 메시 렌더 데이터를 빼므로 런타임에는 다시 읽을 수 없다.
	// 쿠킹된 빌드만 이 값을 쓴다. 에디터는 항상 메시를 직접 읽으므로 저장된 값이 낡아도 영향이 없고, 쿠킹 저장이 다시 계산한다.
	UPROPERTY()
	FBreachSurfaceSource CookedSource;
	// CookedSource를 읽은 메시. 지금 메시와 다르면 CookedSource를 쓰지 않는다.
	UPROPERTY()
	TObjectPtr<UStaticMesh> CookedSourceMesh;

	// 서버가 받은 피격 순서 그대로의 기록과 그 기록이 가리키는 커터 설정. 서버만 추가하며 항목은 바꾸지 않는다.
	// 벽 액터가 복제되면 엔진이 같은 벽끼리 짝지어 보내므로 벽 ID는 따로 없다.
	UPROPERTY(ReplicatedUsing=OnRep_HitLog)
	TArray<FBreachNetSource> HitSources;
	UPROPERTY(ReplicatedUsing=OnRep_HitLog)
	TArray<FBreachNetHit> HitLog;
	// 서버가 ResetSurface로 벽을 되돌린 횟수. 바뀌면 클라이언트도 되돌리고 그 뒤 기록부터 적용한다.
	UPROPERTY(ReplicatedUsing=OnRep_HitLog)
	int32 ResetCount = 0;
	// HitSources와 같은 인덱스의 커터 사본
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBreachSourceComponent>> HitCutters;
	// 이 기계가 적용한 HitLog 수와 리셋 번호
	int32 AppliedHitCount = 0;
	int32 AppliedResetCount = 0;
	bool bWarnedHitLogFull = false;

	UPROPERTY(Transient)
	TObjectPtr<UMaterialInstanceDynamic> DisplayMaterialInstance;
	UPROPERTY(Transient)
	TArray<TObjectPtr<UMaterialInterface>> OriginalDisplayOverrides;
	bool bDisplayOverridesCaptured = false;
	void RefreshDisplayMaterial();

#if WITH_EDITOR
	// GetCellGridForDebug가 쓰는 표시용 원본 캐시(BreachableSurfaceComponentDebug.cpp). 런타임 파손 상태를 생성하거나 변경하지 않는다.
	mutable TWeakObjectPtr<UStaticMesh> DebugSourceMesh;
	mutable const void* DebugRenderData = nullptr;
	mutable bool bDebugSourceValid = false;
	mutable FPlanarUVMapping DebugUVs[2];
	mutable UE::Geometry::FAxisAlignedBox2d DebugBounds;
	mutable FVector2d DebugDepth = FVector2d::ZeroVector;
#endif

	// Proxy 수명과 원본 표시·충돌 복원 상태
	UPROPERTY(Transient)
	TObjectPtr<UBreachSurfaceProxy> SurfaceProxy;

	UPROPERTY(Transient)
	TObjectPtr<UBreachSimpleProxy> SimpleProxy;

	UPROPERTY(Transient)
	TObjectPtr<UBreachDecorationComponent> Decorations;

	// 한 번의 피격에서 채택된 절삭만 모아 최종 메시 반영 뒤 한 번 처리한다.
	TArray<UE::Geometry::FAxisAlignedBox2d> PendingDecorationCuts;
	// 같은 피격으로 사라진 도형(커터와 고립 조각의 외곽). Deco가 이 범위만 다시 계산한다.
	TArray<UE::Geometry::FPolygon2d> PendingDecorationRemoved;

	// 브리칭 작업은 표면마다 하나만 실행한다. 실행 중 들어온 피격은 다음 작업 하나에 순서대로 모은다.
	TSharedPtr<FBreachJob, ESPMode::ThreadSafe> BreachJob;
	TSharedPtr<FBreachJob, ESPMode::ThreadSafe> PendingBreachJob;
	uint64 BreachGeneration = 0;
	// 작업 스레드가 읽는 재질 에셋을 반영이 끝날 때까지 붙잡는다.
	UPROPERTY(Transient)
	TArray<TObjectPtr<UBreachSurfaceMaterial>> BreachJobMaterials;

	ECollisionEnabled::Type OriginalCollisionEnabled = ECollisionEnabled::QueryAndPhysics;
	bool bOriginalVisible = true;
	bool bOriginalHiddenInGame = false;

	// 원본 경계와 절단 후 남은 영역 // 지워도 될듯하다.
	UE::Geometry::FPolygon2d OriginalOuter;
	// 원본 UV·경계·두께와 셀 크기. CreateSurfaceProxy가 정하고 작업에는 복사만 한다.
	FBreachSurfaceLayout Layout;

	// 현재 표면상태 (필수). 계산하는 동안 작업이 들고 있다가 RestoreWork로 돌려준다.
	FBreachSurfaceModel Model;
	// Model.SimpleCollision을 이동 충돌로 굽는 비동기 대기열. 표면 수명이 바뀌면 Invalidate한다.
	FBreachSimpleCollisionQueue SimpleCollisionQueue;

public:
	// Getters / Setters

	UBreachSurfaceMaterial* GetSurfaceMaterial() const;
	void SetSurfaceMaterial(UBreachSurfaceMaterial* InSurfaceMaterial);

	/** 아직 제거되지 않은 누적 피해 기록 수를 반환한다. 총 피격 횟수와는 다르다. */
	int32 GetAccumulatedHitCount() const
	{
		return Model.DamageAccumulator.Num();
	}
};
