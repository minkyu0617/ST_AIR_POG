using UnrealBuildTool;

public class FPG : ModuleRules
{
	public FPG(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;

		// 여러 .cpp 가 익명 네임스페이스에 같은 이름(M 등)의 상수를 둡니다. 유니티 빌드는 파일이 추가될 때마다
		// 묶음이 바뀌어 이 이름들이 충돌하므로 끕니다 (2026-12-02, 파일 수가 적어 빌드 시간 영향은 작음).
		bUseUnity = false;

		// 모듈 루트를 include 기준점으로 삼습니다.
		// docs/16 §16.12는 폴더를 계층으로 쓰므로(Flight/ Combat/ UI/ ...)
		// 폴더 간 include가 계속 생깁니다. 이렇게 해두면 상대 경로(../../) 없이
		//   #include "Flight/FlightMovementComponent.h"
		// 처럼 계층이 드러나는 형태로 쓸 수 있고, 파일을 옮겨도 안 깨집니다.
		PublicIncludePaths.Add(ModuleDirectory);

		PublicDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "InputCore", "EnhancedInput" });

		PrivateDependencyModuleNames.AddRange(new string[] { });

		// UI — 인게임 HUD (docs/09 §9.4). UMG 위젯을 C++ 로 구성합니다.
		// CommonUI(입력 장치별 아이콘 전환)는 플러그인 활성화가 필요해 M2 에 추가합니다.
		PrivateDependencyModuleNames.AddRange(new string[] { "Slate", "SlateCore", "UMG" });

		// 로딩 화면 — PSO 사전 컴파일 대기 (FShaderPipelineCache, UI/FPGLoadingScreen)
		PrivateDependencyModuleNames.AddRange(new string[] { "RenderCore" });

		// 코인 효과음 자동 검증 — 실전 테스트가 마스터 출력을 WAV 로 녹음합니다 (docs/06 §6.9).
		PrivateDependencyModuleNames.AddRange(new string[] { "AudioMixer" });

		// 절차적 메시(기체·코인) — UStaticMesh::BuildFromMeshDescriptions (Core/Visual/FPGMeshBuilder)
		PrivateDependencyModuleNames.AddRange(new string[] { "MeshDescription", "StaticMeshDescription" });

		// 챌린지 순위 자체 서버 연동 (D-74, Core/Services/FPGChallengeHttpBackend) — ServerUrl 이 비어 있으면 쓰지 않습니다.
		PrivateDependencyModuleNames.AddRange(new string[] { "HTTP", "Json" });

		// 멀티플레이는 M3입니다. M1은 싱글 전용이므로 아직 켜지 않습니다. → docs/16 §16.17
		// 켤 때는 FPG.uproject의 Plugins에 OnlineSubsystemSteam도 함께 추가해야 합니다.
		// PrivateDependencyModuleNames.AddRange(new string[] { "OnlineSubsystem", "OnlineSubsystemUtils" });
	}
}
