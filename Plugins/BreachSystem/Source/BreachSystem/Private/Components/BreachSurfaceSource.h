#pragma once

#include "CoreMinimal.h"
#include "Geometry/BreachSurfaceSourceData.h"

class UStaticMesh;

/** 원본 StaticMesh에서 파괴 표면을 읽는다. 표면 초기화, 쿠킹 저장, Editor 표시 조회가 같은 LOD0/UV 검증을 쓴다. */
namespace BreachSurfaceSource
{
	/**
	 * LOD0 렌더 데이터에서 로컬 경계와 앞·뒷면의 선형 UV 변환을 구한다. 원본 에셋은 수정하지 않는다.
	 * 원본이 없으면 그대로 false다. 렌더 데이터·CPU 접근·치수·UV 문제는 원본 이름과 함께 경고를 남기고 false다.
	 * 쿠킹된 서버에는 렌더 데이터가 없으므로, 거기서는 쿠킹 때 읽어 저장한 값을 쓴다.
	 */
	bool ReadSurface(const UStaticMesh* SourceStaticMesh, FBreachSurfaceSource& OutSource);
}
