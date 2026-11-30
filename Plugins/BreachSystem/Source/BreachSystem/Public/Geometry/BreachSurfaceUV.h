#pragma once

#include "CoreMinimal.h"
#include "BreachSurfaceUV.generated.h"

// 벽의 로컬 XZ 위치를 텍스처 UV로 바꾸는 규칙을 저장하는 구조체
// UV = Offset + X * PerX + Z * PerZ;
// 쿠킹 때 원본에서 읽은 값을 컴포넌트에 저장하므로 리플렉션한다. UHT는 FVector2d 별칭을 모르므로 FVector2D로 적는다(같은 타입).
USTRUCT()
struct FPlanarUVMapping
{
	GENERATED_BODY()

	UPROPERTY()
	FVector2D Offset = FVector2D::ZeroVector; // X=0, Z=0에서의 UV
	UPROPERTY()
	FVector2D PerX = FVector2D::ZeroVector;   // X가 1 증가할 때 UV 변화량
	UPROPERTY()
	FVector2D PerZ = FVector2D::ZeroVector;   // Z가 1 증가할 때 UV 변화량
};

namespace BreachSurfaceUV
{
	/** 앞·뒷면에 같은 로컬 원점과 축을 사용한다. 실패하면 기존 매핑을 보존한다. */
	BREACHSYSTEM_API bool MakeWorldSizeMapping(const FVector& WorldScale, const FVector2D& TileSizeCm, FPlanarUVMapping& OutMapping, FString& OutError);
}
