using UnrealBuildTool;

// FPG — 부팅 화면 모듈 (LoadingPhase = PreLoadingScreen).
// 엔진이 셰이더·에셋을 준비하는 동안(게임 모듈이 뜨기 전) MoviePlayer 로 Slate 화면을 띄웁니다.
// 게임 모듈(FPG)에 의존하지 않습니다 — 게임 모듈보다 먼저 로드되기 때문입니다.
public class FPGStartup : ModuleRules
{
	public FPGStartup(ReadOnlyTargetRules Target) : base(Target)
	{
		PCHUsage = PCHUsageMode.UseExplicitOrSharedPCHs;
		PrivateDependencyModuleNames.AddRange(new string[] { "Core", "CoreUObject", "Engine", "MoviePlayer", "Slate", "SlateCore" });
	}
}
