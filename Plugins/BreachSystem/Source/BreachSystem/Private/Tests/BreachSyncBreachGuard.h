#pragma once

// 테스트 전용: 피해를 준 직후 결과를 확인하는 테스트가 비동기 브리칭 설정과 관계없이 그 자리에서 반영되게 한다.
#if WITH_EDITOR && WITH_DEV_AUTOMATION_TESTS
#include "Data/BreachSystemSettings.h"
#include "Templates/UnrealTemplate.h"

struct FBreachSyncBreachGuard
{
	TGuardValue<bool> Guard;

	FBreachSyncBreachGuard()
		: Guard(GetMutableDefault<UBreachSystemSettings>()->bAsyncBreach, false)
	{
	}
};

// 테스트 전용: 절단 직후 트레이스로 구멍을 확인하는 테스트가 프로젝트 Config의 비동기 Complex 설정과 관계없이 같은 프레임 충돌을 보게 한다.
// 비동기 Cooking은 두 번째 절단부터 적용되고 완료 콜백이 게임 스레드 태스크로 오므로, 테스트 함수 안에서는 이전 충돌이 그대로 남는다.
struct FBreachSyncComplexCollisionGuard
{
	TGuardValue<bool> Guard;

	FBreachSyncComplexCollisionGuard()
		: Guard(GetMutableDefault<UBreachSystemSettings>()->bAsyncComplexCollision, false)
	{
	}
};
#endif
