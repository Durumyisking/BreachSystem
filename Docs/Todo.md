# 데디 서버 브리치 남은 할 일

2026-12-03 기준이다. 클라이언트 구멍 동기화와 데디 서버의 그리기용 계산 생략까지 끝났다. 위에서부터 중요한 순서다.

## 플러그인

### 1. 동기화되지 않는 공개 API (완료, 2026-12-03)
- `ResetSurface`: 서버가 피격 기록을 비우고 리셋 번호(`ResetCount`)를 올린다. 클라이언트는 번호가 바뀌면 벽을 되돌리고, 그 뒤 기록만 적용한다. 클라이언트에서 부르면 무시한다.
- `ApplyCutterPolygon`: 테스트 전용 도구로 주석에 적었다. 피격 기록을 거치지 않아 동기화되지 않으므로 게임 코드에서 쓰지 않는다.

### 2. 배포 서버 OS에서 구멍이 같은지 확인
"서버와 클라이언트 구멍이 비트 단위로 같다"는 결과는 같은 Windows 바이너리끼리 확인한 것이다. 리눅스 서버처럼 컴파일러가 다르면 부동소수 계산이 미세하게 달라 구멍이 어긋날 수 있다.
- 할 일: 실제 배포할 서버 OS로 서버를 띄우고, Windows 클라이언트와 표면 지문(`surface fingerprint`)을 비교한다.
- 방법: `Source/BreachTest/Tests/BreachServerWallProbe.cpp` 머리 주석의 서버·클라이언트 프로브

### 3. 늦은 접속 때 다시 계산하는 비용
늦게 들어온 클라이언트는 벽의 피격 기록을 처음부터 전부 다시 계산한다. 수백 발은 괜찮겠지만, 벽 하나에 수천 발이 쌓이면 접속 순간에 계산이 몰릴 수 있다.
- 할 일: 피격 수별(100, 1000, 수천 발)로 늦은 접속 클라이언트의 재계산 시간을 잰다. 크면 상태 스냅샷 같은 대안을 검토한다.

### 4. 레벨 스트리밍 확인
스트리밍 레벨의 벽이 클라이언트에서 내려갔다가 다시 올라올 때 구멍이 복원되는지 확인하지 않았다. 다시 로드된 벽은 적용한 기록 수가 0부터 시작한다.

### 5. Iris 복제로 바꿀 때 확인
지금은 기본 복제 시스템을 쓴다(`iris="0"`). Iris로 바꾸면 `HitSources`의 커터 설정(`FBreachSourceOption`, `TInstancedStruct` 포함)이 그대로 전송되는지 다시 확인해야 한다.

### 6. 쏜 사람 화면의 구멍 예측
쏜 사람도 서버를 한 번 다녀온 뒤에 구멍을 본다. 지연이 체감되면 클라이언트 예측을 검토한다.

### 7. 서버의 피격당 CPU 비용
플레이어가 많아 동시에 벽을 쏠 때 서버가 감당하는 피격당 계산 비용을 재지 않았다.

### 8. 플러그인 계약 문서화
플러그인은 서버로 넘어온 피해를 검증된 것으로 받는다. 클라이언트 판정을 쓰는 게임은 피해를 넘기기 전에 직접 검증해야 한다는 점을 `HandleBreachDamage` 주석이나 플러그인 문서에 적는다.

## 배포

### 9. 5.8.4 쿠킹 서버 최종 확인
클라이언트 동기화와 그리기용 계산 생략을 넣은 상태로 5.8.4 서버를 다시 빌드·쿠킹하고 벽 파괴 프로브를 돌린다.
- Clevvon 에디터를 닫은 상태에서 한다. 공유 엔진 DLL이 잠기기 때문이다.
- 명령: `BuildProject_Server_5.8.4.bat`, `CookServer_5.8.4.bat`

### 10. 배포용 패키징
5.8.4 소스 엔진에 `UnrealPak.exe`가 없어서 서버를 쿠킹된 파일 그대로만 만들었다.
- 할 일: 서버와 클라이언트를 같은 엔진·같은 코드로 패키징하고, 다른 PC에서 접속해 확인한다.

## 플러그인 판매 준비

### 11. 플레이 가능한 샘플맵
플러그인 `LV_Sample`을 새로 만든다. 구매자가 Play만 누르면 바로 쏴 볼 수 있어야 하고, 플러그인 `Content`와 `/Engine` 에셋만 써야 한다.
- 지금 `LV_Sample`은 조명, 바닥, PlayerStart뿐인 거의 빈 레벨이다. 없는 `/BreachSystem/Actor/B_BreachSourceTest`를 가리키는 깨진 참조가 있고, `Lvl_Shooter` 이름 문자열이 남아 있다(의존성은 아님).
- `LV_Benchmark`는 `LV_Sample`로 가는 리다이렉터(1.3KB)다. 쓰는 곳이 없으면 정리한다.

### 12. 플러그인에 남은 프로젝트 의존
- `BreachWoodAccumulateBenchTest`가 프로젝트의 권총(`/Game/Variant_Shooter/...`)과 `/Game/Level/LV_Test`를 불러온다. 프로젝트 모듈로 옮기거나 플러그인 에셋으로 바꾼다.
- `BreachPatternEditor`의 재질 선택이 `/BreachSystem/SurfaceMaterial/` 경로만 보여 준다. 구매자가 만든 재질은 목록에 나오지 않는다.

### 13. 데칼
2026-12-03에 플러그인 재질 3개의 데칼(`CutDecoration.Material`)을 비웠다. 재배포 금지 팩(FreeSurfaceDecals5Pack)이기 때문이다. 데칼을 넣은 사본은 프로젝트의 `/Game/BreachSystem/SurfaceMaterial/`에 있다. 판매판에 넣을 자체 데칼은 천천히 구한다.

### 14. 판매 정보와 빌드 검증
- `.uplugin`의 Description, Category, DocsURL, SupportURL
- 소스 저작권 표기: 129개 중 122개에 없음, 4개 Epic 템플릿 문구, 3개 자리표시 그대로
- `RunUAT BuildPlugin`으로 플러그인 단독 빌드(Development, Shipping)
- Fab 등록 때 AI 생성 콘텐츠 표시(벽·Deco 텍스처가 생성 이미지)
- 문서: 별도 웹페이지에 설명서를 쓰고, 같은 HTML을 로컬에도 넣는다

## 게임 코드(Shooter 샘플, 플러그인 범위 밖)

FPS 게임을 만드는 쪽에서 처리할 문제다. 기록만 남긴다.
- 서버가 클라이언트의 히트 결과를 검사 없이 믿는다: `ShooterWeapon.cpp`의 `ServerNotifyHit_Implementation`
- 발사 모션 멀티캐스트를 클라이언트가 불러서, 다른 사람에게는 안 보인다: `ShooterWeapon.cpp`의 `Fire()`
- 탄약을 클라이언트가 센다: `ShooterWeapon.cpp`의 `Fire()` 안 `--CurrentBullets`
