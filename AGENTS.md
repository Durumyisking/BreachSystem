# BreachTest Project Instructions

## Work Contract
- Treat the repository root and its `.uproject` as the authoritative project boundary.
- Inspect the installed engine association, module layout, target files, build scripts, and current tests before proposing commands or APIs.
- Verify project behavior from local code and configuration first. Verify general Unreal API behavior from the matching official documentation, then installed engine source when documentation is insufficient.
- Define the requested outcome, excluded scope, and observable verification before implementation.

## Editor And Asset Safety
- Always build this project by running `BuildProject_Editor.bat` from the repository root.
- Do not invoke Unreal Engine's `Build.bat`, `UnrealBuildTool.exe`, or `UnrealBuildTool.dll` directly for this project.
- Do not substitute IDE Build or Live Coding for the required `BuildProject_Editor.bat` build unless the user explicitly requests it.
- Treat `.uasset` and `.umap` files as Editor-owned binary state. Change them through the Editor, a reviewed Editor tool, a commandlet, or supported MCP tools; never patch their bytes directly.
- Do not save, rename, move, or delete assets beyond the exact user-authorized scope.

## Implementation Discipline
- Prefer one owner and one authoritative execution path for initialization, mutation, persistence, restoration, synchronization, and invalidation.
- Keep durable state and domain rules in C++; use Blueprint for presentation, authored composition, and stable high-level hooks.
- Split files by responsibility, ownership, or lifecycle, not merely to reduce context size.
- When a deterministic Editor task repeats or repeatedly needs the same user input, consider promoting it to a reusable Editor tool instead of regenerating one-off code.
- Completion requires evidence appropriate to the change: a safe project build for C++, the narrowest relevant automation test, asset reinspection or Blueprint compilation for asset work, and a visual or PIE check for spatial or presentation work.

## Unreal MCP

- Unreal 에디터 작업은 Unreal MCP로 수행한다. 에디터가 닫혀 있으면 대상 프로젝트나 작업용 워크트리의 .uproject를 직접 열고, 공식 ModelContextProtocol 플러그인과 로컬 MCP 서버가 꺼져 있으면 직접 활성화한다.
- Codex의 unreal-mcp 연결이 비활성화되어 있으면 활성화하고 다시 연결한다. MCP 도구를 호출해 연결된 프로젝트와 워크트리가 작업 대상과 일치하는지 확인한 뒤 진행한다.
- 에디터 실행 후 1분 안에 Unreal MCP가 연결되지 않으면 에디터 실행 상태, 시작 로그, 로컬 MCP 포트를 확인한다. 시작 오류나 에디터 종료가 확인되면 즉시 원인을 조사한다.
- MCP 연결이나 도구가 실패하면 원인을 확인해 복구하고, 연결과 필요한 도구를 검증한 뒤 재개한다. 복구 방법이 불명확하거나 선택이 필요한 경우, 확인한 원인과 필요한 결정을 사용자에게 묻는다.

## Rule And Skill Routing
- For every Unreal task, read `Docs/Rules/Unreal-Development-Rules.md`.
- For BreachPlugin videos, read `Docs/BreachPlugin/영상 제작 지침.md` and use the dedicated filming worktree.
- For C++ implementation, reflection, module dependency, or Blueprint-facing native API work, read `Docs/Rules/Unreal-Cpp-Rules.md` and use `unreal-cpp-implementation`.
- For repeated Editor or asset workflows, use `unreal-editor-automation`.
- For Unreal MCP work, read `Docs/Rules/Unreal-MCP-Rules.md` and use `unreal-mcp-editor`; do not proceed unless the installed engine is UE 5.8 or newer and the official plugin is present.
- Project-specific build commands, test filters, module ownership, save rules, and naming conventions belong in project-local rules and override this reusable baseline.
