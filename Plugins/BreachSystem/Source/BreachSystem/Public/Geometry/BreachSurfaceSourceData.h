#pragma once

#include "CoreMinimal.h"
#include "Geometry/BreachSurfaceUV.h"
#include "BreachSurfaceSourceData.generated.h"

/**
 * 파괴 표면이 원본 StaticMesh에서 읽는 값의 전부. 표면 초기화는 메시 자체가 아니라 이 값만 쓴다.
 * 쿠킹 때 읽어 컴포넌트에 저장해 두면, 렌더 데이터가 없는 쿠킹된 서버도 클라이언트와 같은 값으로 표면을 만든다.
 */
USTRUCT()
struct FBreachSurfaceSource
{
	GENERATED_BODY()

	/** 원본 LOD0 정점의 로컬 경계. 컴포넌트 스케일은 포함하지 않는다. */
	UPROPERTY()
	FBox Bounds = FBox(ForceInit);

	/** 면별 선형 UV 변환. [0]은 -Y 면, [1]은 +Y 면이다. */
	UPROPERTY()
	FPlanarUVMapping UVs[2];
};
