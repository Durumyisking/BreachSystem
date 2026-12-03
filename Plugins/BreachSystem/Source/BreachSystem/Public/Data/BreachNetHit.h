#pragma once

#include "CoreMinimal.h"
#include "Data/BreachSourceOption.h"
#include "BreachNetHit.generated.h"

/** 피격 기록이 가리키는 커터. 같은 설정의 피격은 한 항목을 함께 쓴다. */
USTRUCT()
struct FBreachNetSource
{
	GENERATED_BODY()

	UPROPERTY()
	FBreachSourceOption Option;

	UPROPERTY()
	float BreachDamage = 0.f;
};

/**
 * 서버가 받은 피격 하나. 서버와 클라이언트가 이 값만으로 같은 구멍을 만든다.
 * 맞은 점은 float로 저장하고 서버도 그 float 값으로 계산한다. 원래 double을 쓰면 클라이언트가 받는 값과 비트가 달라 구멍이 어긋난다.
 */
USTRUCT()
struct FBreachNetHit
{
	GENERATED_BODY()

	/** 표면 로컬 좌표의 맞은 점. Y로 앞뒷면을 고른다. */
	UPROPERTY()
	FVector3f LocalPoint = FVector3f::ZeroVector;

	/** 벽의 HitSources 인덱스 */
	UPROPERTY()
	uint8 Source = 0;
};
