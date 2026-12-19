#include "UI/FPGMenuWidget.h"
#include "UI/FPGScenarioScreens.h"
#include "UI/FPGChallengeScreens.h"

#include "UI/FPGHudStyle.h"
#include "UI/FPGUiKit.h"
#include "Core/Services/FPGDataRegistry.h"
#include "Core/Services/FPGProfileSubsystem.h"
#include "Flight/FPGInputHandler.h"
#include "Gameplay/FPGTeamBattle.h"
#include "Modes/FPGFrontEndGameMode.h"
#include "Net/FPGRoomSubsystem.h"
#include "UI/FPGLobbyWidget.h"
#include "UI/FPGTeamSelectWidget.h"
#include "UI/FPGPilotPreview.h"
#include "Pilots/FPGPilotAppearance.h"
#include "Pilots/FPGPilotStudio.h"
#include "Squadron/FPGSquadronSubsystem.h"
#include "World/FPGMapLayout.h"

#include "Blueprint/WidgetTree.h"
#include "Brushes/SlateColorBrush.h"
#include "Brushes/SlateRoundedBoxBrush.h"
#include "Components/BackgroundBlur.h"
#include "Components/Border.h"
#include "Components/ButtonSlot.h"
#include "Components/CanvasPanel.h"
#include "Components/CanvasPanelSlot.h"
#include "Components/EditableTextBox.h"
#include "Components/HorizontalBox.h"
#include "Components/HorizontalBoxSlot.h"
#include "Components/Image.h"
#include "Components/ProgressBar.h"
#include "Components/ScaleBox.h"
#include "Components/SizeBox.h"
#include "Components/Spacer.h"
#include "Components/TextBlock.h"
#include "Components/UniformGridPanel.h"
#include "Components/UniformGridSlot.h"
#include "Components/VerticalBox.h"
#include "Components/VerticalBoxSlot.h"
#include "Components/WidgetSwitcher.h"
#include "Engine/Engine.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "GameFramework/GameUserSettings.h"
#include "GameFramework/PlayerController.h"
#include "Kismet/KismetSystemLibrary.h"
#include "Rendering/DrawElements.h"
#include "Styling/CoreStyle.h"
#include "Engine/Texture2D.h"

#define LOCTEXT_NAMESPACE "FPGMenu"

using namespace FPGHud;
using namespace FPGUi;

namespace
{
	using namespace FPGHud;

	// ── 레이아웃 (1080p 기준 px — UMG DPI 커브가 해상도에 맞춥니다) ──
	constexpr float Edge = 64.f;
	constexpr float NavWidth = 360.f;
	constexpr float ContentLeft = Edge + NavWidth + 40.f;
	/** 스탯 막대 눈금 — 단일 스탯 최대치(현재 38)보다 약간 크게. 표시 전용 (P5 대상 아님). */
	constexpr float StatBarScale = 40.f;

	// ── 표시 문자열 (UI 문구 — 밸런스 값 아님) ─────────────────
	// TODO(M2): 문자열 테이블(docs/09 §9.8)로 옮깁니다. 지금은 LOCTEXT 로 수집만 됩니다.


	FText ModeDesc(FName Id)
	{
		// FPG.md §2 "모드 3종"
		if (Id == TEXT("SingleEndurance")) { return LOCTEXT("ModeDesc_Endurance", "가장 멀리. 끝없이 어려워지는 하늘에서 기록에 도전합니다."); }
		if (Id.ToString().StartsWith(TEXT("Speed"))) { return LOCTEXT("ModeDesc_Speed", "가장 먼저 도착. 상점 POI 에 들를지가 승부를 가릅니다."); }
		if (Id == TEXT("BattleTeam")) { return LOCTEXT("ModeDesc_Team", "팀 대 팀. 아군 봇과 편대를 짜서 적 팀을 전멸시키거나 상대 거점에 골인하십시오."); }
		if (Id.ToString().StartsWith(TEXT("Battle"))) { return LOCTEXT("ModeDesc_Battle", "최후 생존. 코인으로 무기를 사고 상대를 떨어뜨리십시오."); }
		return FText::GetEmpty();
	}

	FText ModeCategory(FName Id, const FFPGModeRow* Row)
	{
		const bool bTeam = Row && Row->TeamCountMax > 0;
		if (Id == TEXT("SingleEndurance")) { return LOCTEXT("Cat_Single", "싱글"); }
		return bTeam ? LOCTEXT("Cat_MultiTeam", "멀티 · 팀") : LOCTEXT("Cat_MultiSolo", "멀티 · 개인");
	}

	/** DT_Mode 행을 한 줄 규칙으로 — 값은 CSV 그대로 (P5). */
	FText ModeRules(const FFPGModeRow* Row)
	{
		if (!Row) { return FText::GetEmpty(); }
		TArray<FText> Parts;
		if (Row->Lives < 0)       { Parts.Add(FText::Format(LOCTEXT("RuleRespawn", "무제한 부활 ({0}초)"), FText::AsNumber(FMath::RoundToInt(Row->RespawnDelay)))); }
		else if (Row->Lives > 0)  { Parts.Add(FText::Format(LOCTEXT("RuleLives", "목숨 {0}"), FText::AsNumber(Row->Lives))); }
		if (Row->TimeLimitSec > 0.f)
		{
			const int32 Sec = FMath::RoundToInt(Row->TimeLimitSec);
			Parts.Add(FText::Format(LOCTEXT("RuleTime", "제한 {0}:{1}"), FText::AsNumber(Sec / 60),
				FText::FromString(FString::Printf(TEXT("%02d"), Sec % 60))));
		}
		else { Parts.Add(LOCTEXT("RuleNoTime", "시간 제한 없음")); }
		if (Row->TeamCountMax > 0)
		{
			Parts.Add(Row->TeamCountMin == Row->TeamCountMax
				? FText::Format(LOCTEXT("RuleTeamsN", "팀 {0}"), FText::AsNumber(Row->TeamCountMax))
				: FText::Format(LOCTEXT("RuleTeams", "팀 {0}~{1}"), FText::AsNumber(Row->TeamCountMin), FText::AsNumber(Row->TeamCountMax)));
			if (Row->TeamSize > 0) { Parts.Add(FText::Format(LOCTEXT("RuleTeamSize", "최대 {0}:{0}"), FText::AsNumber(Row->TeamSize))); }
		}
		return FText::Join(LOCTEXT("RuleSep", " · "), Parts);
	}



	/** 가장 높은 스탯으로 역할을 붙입니다 — 데이터가 바뀌면 같이 바뀝니다. */
	FText AircraftRole(const FFPGAircraftRow* Row)
	{
		if (!Row) { return FText::GetEmpty(); }
		const int32 V[5] = { Row->Speed, Row->Accel, Row->Turn, Row->Durability, Row->BoostPower };
		int32 Best = 0;
		bool bFlat = true;
		for (int32 i = 1; i < 5; ++i)
		{
			if (V[i] != V[0]) { bFlat = false; }
			if (V[i] > V[Best]) { Best = i; }
		}
		if (bFlat) { return LOCTEXT("Role_Balance", "밸런스"); }
		switch (Best)
		{
		case 0:  return LOCTEXT("Role_Speed", "스피드");
		case 1:  return LOCTEXT("Role_Accel", "가속");
		case 2:  return LOCTEXT("Role_Turn", "기동");
		case 3:  return LOCTEXT("Role_Tank", "탱커");
		default: return LOCTEXT("Role_Boost", "부스트");
		}
	}

	FText PerkText(const FString& Perks)
	{
		if (Perks.IsEmpty()) { return LOCTEXT("PerkNone", "고유 성능 없음"); }
		TArray<FString> Tokens;
		Perks.ParseIntoArray(Tokens, TEXT(";"));
		TArray<FText> Out;
		for (const FString& T : Tokens)
		{
			if (T == TEXT("SLOT_PLUS"))           { Out.Add(LOCTEXT("Perk_Slot", "아이템 슬롯 +1")); }
			else if (T == TEXT("GUN_PLUS"))       { Out.Add(LOCTEXT("Perk_Gun", "기총 강화")); }
			else if (T == TEXT("STEALTH"))        { Out.Add(LOCTEXT("Perk_Stealth", "스텔스")); }
			else if (T == TEXT("MISSILE_PLUS"))   { Out.Add(LOCTEXT("Perk_Missile", "미사일 강화")); }
			else if (T == TEXT("GUIDED_ROCKETS")) { Out.Add(LOCTEXT("Perk_Guided", "유도 로켓")); }
			else if (T == TEXT("FLARE_PLUS"))     { Out.Add(LOCTEXT("Perk_Flare", "플레어 강화")); }
			else if (T == TEXT("DRONE_CARRIER"))  { Out.Add(LOCTEXT("Perk_Drone", "드론 3기 (기총 · 정찰 · 자폭)")); }
			else                                   { Out.Add(FText::FromString(T)); }
		}
		return FText::Join(LOCTEXT("PerkSep", " · "), Out);
	}

	FText ModuleName(FName Id)
	{
		// docs/07 §7.3 부품 표
		if (Id.IsNone())                         { return LOCTEXT("Mod_None", "비어 있음"); }
		if (Id == TEXT("MOD_LIGHT_FRAME"))       { return LOCTEXT("Mod_Light", "경량 프레임"); }
		if (Id == TEXT("MOD_ARMOR_PLATE"))       { return LOCTEXT("Mod_Armor", "강화 장갑"); }
		if (Id == TEXT("MOD_WIDE_INTAKE"))       { return LOCTEXT("Mod_Intake", "확장 인테이크"); }
		if (Id == TEXT("MOD_PRECISION_SIGHT"))   { return LOCTEXT("Mod_Sight", "정밀 조준기"); }
		if (Id == TEXT("MOD_FIRE_SUPPRESSOR"))   { return LOCTEXT("Mod_Fire", "자동 소화 장치"); }
		if (Id == TEXT("MOD_EXT_MAGAZINE"))      { return LOCTEXT("Mod_Mag", "확장 탄창"); }
		return FText::FromName(Id);
	}

	FText StatLabel(const FString& Key)
	{
		if (Key == TEXT("Accel"))         { return LOCTEXT("St_Accel", "가속"); }
		if (Key == TEXT("Durability"))    { return LOCTEXT("St_Dur", "내구"); }
		if (Key == TEXT("Turn"))          { return LOCTEXT("St_Turn", "선회"); }
		if (Key == TEXT("MaxSpeed"))      { return LOCTEXT("St_MaxSpeed", "최고속"); }
		if (Key == TEXT("BoostDuration")) { return LOCTEXT("St_BoostDur", "부스트 지속"); }
		if (Key == TEXT("GunSpread"))     { return LOCTEXT("St_Spread", "기총 탄퍼짐"); }
		if (Key == TEXT("ItemDamage"))    { return LOCTEXT("St_ItemDmg", "아이템 데미지"); }
		return FText::FromString(Key);
	}

	/** "Accel:1.08;Durability:0.88" → "가속 +8% · 내구 −12%" (곱셈 배율, docs/17 §17.5). */
	FText ModuleEffect(const FFPGModuleRow* Row)
	{
		if (!Row) { return FText::GetEmpty(); }
		TArray<FString> Pairs;
		Row->StatModifiers.ParseIntoArray(Pairs, TEXT(";"));
		TArray<FText> Out;
		for (const FString& P : Pairs)
		{
			FString Key, Val;
			if (!P.Split(TEXT(":"), &Key, &Val)) { continue; }
			const float V = FCString::Atof(*Val);
			if (Key == TEXT("ImmuneBurning")) { Out.Add(LOCTEXT("Eff_Fire", "화염 상태 무효")); continue; }
			if (Key == TEXT("ItemAmmo"))      { Out.Add(FText::Format(LOCTEXT("Eff_Ammo", "아이템 탄수 +{0}"), FText::AsNumber(FMath::RoundToInt(V)))); continue; }
			const int32 Pct = FMath::RoundToInt((V - 1.f) * 100.f);
			Out.Add(FText::Format(LOCTEXT("Eff_Pct", "{0} {1}{2}%"), StatLabel(Key),
				FText::FromString(Pct >= 0 ? TEXT("+") : TEXT("−")), FText::AsNumber(FMath::Abs(Pct))));
		}
		return FText::Join(LOCTEXT("EffSep", " · "), Out);
	}

	FText OnOff(bool b) { return b ? LOCTEXT("On", "켬") : LOCTEXT("Off", "끔"); }

	FText Percent(float V) { return FText::Format(LOCTEXT("PctFmt", "{0}%"), FText::AsNumber(FMath::RoundToInt(V * 100.f))); }

	UGameUserSettings* GUS() { return GEngine ? GEngine->GetGameUserSettings() : nullptr; }

	int32 WrapIndex(int32 I, int32 N) { return N <= 0 ? 0 : ((I % N) + N) % N; }
}

// ─────────────────────────────────────────────────────────────
// 버튼
// ─────────────────────────────────────────────────────────────

void UFPGMenuButton::Bind(TFunction<void()> InOnClick)
{
	OnClickFn = MoveTemp(InOnClick);
	OnClicked.AddUniqueDynamic(this, &UFPGMenuButton::HandleClicked);
	OnHovered.AddUniqueDynamic(this, &UFPGMenuButton::HandleHovered);
}

void UFPGMenuButton::HandleClicked()
{
	// 소리를 먼저 — 클릭 처리가 화면을 닫거나 레벨을 옮겨도 소리는 납니다 (UI 음은 일시정지 중에도 재생).
	FPGSounds::Play2D(this, ClickSfx, 1.f, 1.f, /*bUI=*/true);
	if (OnClickFn) { OnClickFn(); }
}

void UFPGMenuButton::HandleHovered()
{
	// 마우스 오버 4종 중 화면별 배정은 미결정 (docs/18 §18.3) — 우선 전 화면 계기판 버튼형 하나로 통일.
	if (GetIsEnabled()) { FPGSounds::Play2D(this, EFPGSfx::UI_Hover_MFD, 1.f, 1.f, /*bUI=*/true); }
}

// ─────────────────────────────────────────────────────────────
// 배경 — 구름 위 새벽 (docs/11 비주얼 톤: 밝은 하늘·운해)
// ─────────────────────────────────────────────────────────────

int32 UFPGMenuBackdrop::NativePaint(const FPaintArgs& Args, const FGeometry& Geo,
	const FSlateRect& MyCullingRect, FSlateWindowElementList& Out,
	int32 LayerId, const FWidgetStyle& InWidgetStyle, bool bParentEnabled) const
{
	const FVector2f Size = FVector2f(Geo.GetLocalSize());
	if (Size.X <= 0.f || Size.Y <= 0.f) { return LayerId; }
	const UWorld* World = GetWorld();
	const float Time = World ? World->GetRealTimeSeconds() : 0.f;
	const float H = Size.Y;

	// 1) 하늘 — 위에서 아래로 (Orient_Horizontal = 가로 띠, 정지점은 Y)
	{
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2f(0.f, 0.f),        Hex(TEXT("06101F"))));
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H * 0.38f), Hex(TEXT("123A63"))));
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H * 0.60f), Hex(TEXT("3F78A8"))));
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H * 0.70f), Hex(TEXT("E6A873"))));
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H * 0.76f), Hex(TEXT("F3C79A"))));
		Stops.Add(FSlateGradientStop(FVector2f(0.f, H),         Hex(TEXT("8FA6C4"))));
		FSlateDrawElement::MakeGradient(Out, LayerId, Geo.ToPaintGeometry(), MoveTemp(Stops), Orient_Horizontal);
	}

	auto Disc = [&](const FVector2f& C, float R, const FLinearColor& Color, int32 Layer)
	{
		const FSlateRoundedBoxBrush Brush(FLinearColor::White, R);
		FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(FVector2f(R * 2.f, R * 2.f), FSlateLayoutTransform(C - FVector2f(R, R))),
			&Brush, ESlateDrawEffect::None, Color);
	};
	auto Ellipse = [&](const FVector2f& C, const FVector2f& Half, const FLinearColor& Color, int32 Layer)
	{
		const FSlateRoundedBoxBrush Brush(FLinearColor::White, Half.Y);
		FSlateDrawElement::MakeBox(Out, Layer, Geo.ToPaintGeometry(Half * 2.f, FSlateLayoutTransform(C - Half)),
			&Brush, ESlateDrawEffect::None, Color);
	};

	// 2) 해 — 수평선 위 오른쪽, 겹친 원으로 번짐
	const FVector2f Sun(Size.X * 0.74f, H * 0.66f);
	for (int32 i = 6; i >= 1; --i)
	{
		Disc(Sun, H * 0.035f * i, Hex(TEXT("FFE2B0"), 0.06f), LayerId + 1);
	}
	Disc(Sun, H * 0.032f, Hex(TEXT("FFF4DC"), 0.95f), LayerId + 1);

	// 3) 운해 — 세 겹, 천천히 흐름 (실시간 기준이라 일시정지와 무관)
	struct FLayer { float Y; float Scale; float Speed; float Alpha; const TCHAR* Color; };
	const FLayer Layers[] = {
		{ 0.74f, 0.9f, 6.f,  0.55f, TEXT("F7E1CB") },
		{ 0.82f, 1.2f, 12.f, 0.70f, TEXT("DCE6F2") },
		{ 0.92f, 1.6f, 22.f, 0.90f, TEXT("EEF3F9") },
	};
	for (int32 L = 0; L < static_cast<int32>(UE_ARRAY_COUNT(Layers)); ++L)
	{
		const FLayer& Ly = Layers[L];
		const float Step = 260.f * Ly.Scale * (H / 1080.f);
		const float Offset = FMath::Fmod(Time * Ly.Speed * (H / 1080.f), Step);
		int32 k = 0;
		for (float X = -Step * 2.f + Offset; X < Size.X + Step * 2.f; X += Step, ++k)
		{
			const float Wobble = FMath::Sin(k * 1.7f + L * 2.3f);
			const FVector2f C(X, H * Ly.Y + Wobble * 10.f * Ly.Scale);
			const FVector2f Half(Step * (0.85f + 0.25f * FMath::Abs(Wobble)), 46.f * Ly.Scale * (H / 1080.f));
			Ellipse(C, Half, Hex(Ly.Color, Ly.Alpha), LayerId + 2 + L);
		}
	}
	// 운해 아래쪽 채움
	FSlateDrawElement::MakeBox(Out, LayerId + 5, Geo.ToPaintGeometry(FVector2f(Size.X, H * 0.07f), FSlateLayoutTransform(FVector2f(0.f, H * 0.93f))),
		FCoreStyle::Get().GetBrush("WhiteBrush"), ESlateDrawEffect::None, Hex(TEXT("EEF3F9"), 0.95f));

	// 4) 멀리 지나가는 비행운 — 해 쪽으로 비스듬히
	{
		const float Cycle = 14.f;
		const float T = FMath::Fmod(Time, Cycle) / Cycle;
		const FVector2f A(Size.X * (0.40f + 0.55f * T), H * (0.30f - 0.10f * T));
		const FVector2f Dir = FVector2f(-1.f, 0.18f).GetSafeNormal();
		for (int32 i = 0; i < 10; ++i)
		{
			const float Len = H * 0.05f;
			const FVector2f P0 = A + Dir * (Len * i);
			const FVector2f P1 = A + Dir * (Len * (i + 1));
			TArray<FVector2f> Pts = { P0, P1 };
			FSlateDrawElement::MakeLines(Out, LayerId + 6, Geo.ToPaintGeometry(), MoveTemp(Pts), ESlateDrawEffect::None,
				Hex(TEXT("FFFFFF"), 0.55f * (1.f - i / 10.f)), true, 2.5f);
		}
		Disc(A, 3.f, Hex(TEXT("FFFFFF"), 0.9f), LayerId + 6);
	}

	// 5) 왼쪽 그늘 — 메뉴 글씨가 밝은 하늘 위에서도 읽히도록 (Orient_Vertical = 세로 띠, 정지점은 X)
	{
		TArray<FSlateGradientStop> Stops;
		Stops.Add(FSlateGradientStop(FVector2f(0.f, 0.f),           Hex(TEXT("030914"), 0.70f)));
		Stops.Add(FSlateGradientStop(FVector2f(Size.X * 0.42f, 0.f), Hex(TEXT("030914"), 0.0f)));
		FSlateDrawElement::MakeGradient(Out, LayerId + 7, Geo.ToPaintGeometry(), MoveTemp(Stops), Orient_Vertical);
	}
	return LayerId + 8;
}

// ─────────────────────────────────────────────────────────────
// 트리 구성
// ─────────────────────────────────────────────────────────────

TSharedRef<SWidget> UFPGMenuWidget::RebuildWidget()
{
	if (WidgetTree && !WidgetTree->RootWidget)
	{
		BuildTree();
	}
	return Super::RebuildWidget();
}

void UFPGMenuWidget::NativeConstruct()
{
	Super::NativeConstruct();
	SetIsFocusable(true);
	Refresh();
}

UFPGProfileSubsystem* UFPGMenuWidget::Profiles() const
{
	return UFPGProfileSubsystem::Get(this);
}

const UFPGDataRegistry* UFPGMenuWidget::Registry() const
{
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
}

bool UFPGMenuWidget::IsModePlayable(FName ModeId)
{
	// 레이스 규칙(체크포인트·결승선)과 멀티(M3)는 아직 없습니다. 거리 도전은 자유 비행으로 시작합니다.
	// 팀전(D-68)은 방 없이도 봇과 팀을 짜서 출격합니다 — 사람과 함께하는 팀전은 멀티 방에서.
	return ModeId == TEXT("SingleEndurance") || ModeId == TEXT("BattleFFA") || ModeId == TEXT("BattleTeam");
}

bool UFPGMenuWidget::IsBattleMode(FName ModeId)
{
	return ModeId.ToString().StartsWith(TEXT("Battle"));
}

void UFPGMenuWidget::BuildTree()
{
	UWidgetTree* T = WidgetTree;

	// ── 데이터 수집 ──
	if (const UFPGDataRegistry* Reg = Registry())
	{
		ModeIds = Reg->GetModeIds();
		ModuleIds = Reg->GetModuleIds();
		PilotIds = Reg->GetPilotIds();
		HelmetIds = Reg->GetPilotGearIds(TEXT("Helmet"));
		SuitIds = Reg->GetPilotGearIds(TEXT("Suit"));
		for (const FName Id : Reg->GetAircraftIds())
		{
			// 프리미엄 기체는 경기 중 비행기 마켓 전용 (docs/07 §7.8) — 격납고에 두지 않습니다.
			const FFPGAircraftRow* Row = Reg->FindAircraft(Id);
			if (Row && Row->Tier != TEXT("Premium")) { HangarAircraft.Add(Id); }
		}
	}
	{
		TMap<FName, FPGMapLayout::FMapData> Maps;
		TArray<FString> Errors;
		FPGMapLayout::LoadAll(FPGMapLayout::GetDefaultCsvPath(), Maps, Errors);
		TArray<const FPGMapLayout::FMapData*> Sorted;
		for (const TPair<FName, FPGMapLayout::FMapData>& P : Maps) { Sorted.Add(&P.Value); }
		Sorted.Sort([](const FPGMapLayout::FMapData& A, const FPGMapLayout::FMapData& B) { return A.Seed < B.Seed; });
		for (const FPGMapLayout::FMapData* M : Sorted)
		{
			FString Label = M->MapId.ToString();
			for (const FFPGMapLayoutRow& R : M->Rows)
			{
				if (R.Kind == FPGMapLayout::KindMeta && !R.Label.IsEmpty()) { Label = R.Label; break; }
			}
			MapIds.Add(M->MapId);
			MapLabels.Add(Label);
			MapColors.Add(M->GroundColor);
		}
	}
	UKismetSystemLibrary::GetSupportedFullscreenResolutions(Resolutions);
	if (Resolutions.Num() == 0)
	{
		Resolutions = { {1280, 720}, {1600, 900}, {1920, 1080}, {2560, 1440}, {3840, 2160} };
	}
	if (UFPGProfileSubsystem* P = Profiles())
	{
		UFPGProfileSave* S = P->GetProfile();
		if (MapIds.Num() > 0 && !MapIds.Contains(S->LastMapId)) { S->LastMapId = MapIds[0]; }
		if (ModeIds.Num() > 0 && !ModeIds.Contains(S->LastModeId)) { S->LastModeId = ModeIds[0]; }
		InspectAircraft = S->AircraftId;
		if (PilotIds.Num() > 0 && !PilotIds.Contains(S->PilotId)) { S->PilotId = PilotIds[0]; }
		InspectPilot = S->PilotId;
	}

	// ── 트리 ──
	UCanvasPanel* Root = T->ConstructWidget<UCanvasPanel>(UCanvasPanel::StaticClass(), TEXT("HomeRoot"));
	T->RootWidget = Root;

	{
		UFPGMenuBackdrop* Backdrop = CreateWidget<UFPGMenuBackdrop>(this, UFPGMenuBackdrop::StaticClass());
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Backdrop);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
	}
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Sized(T, BuildNav(), NavWidth, 0.f));
		S->SetAnchors(FAnchors(0.f, 0.f));
		S->SetPosition(FVector2D(Edge, Edge));
		S->SetAutoSize(true);
	}
	{
		UCanvasPanelSlot* S = Root->AddChildToCanvas(Sized(T, BuildPilotCard(), NavWidth, 0.f));
		S->SetAnchors(FAnchors(0.f, 1.f));
		S->SetAlignment(FVector2D(0.f, 1.f));
		S->SetPosition(FVector2D(Edge, -Edge));
		S->SetAutoSize(true);
	}
	{
		PageSwitcher = T->ConstructWidget<UWidgetSwitcher>();
		PageSwitcher->AddChild(BuildPlayPage());
		PageSwitcher->AddChild(BuildPilotPage());
		PageSwitcher->AddChild(BuildEnvPage());
		Lobby = CreateWidget<UFPGLobbyWidget>(this, UFPGLobbyWidget::StaticClass());
		PageSwitcher->AddChild(Lobby);
		PageSwitcher->AddChild(BuildSoloPage());
		UCanvasPanelSlot* S = Root->AddChildToCanvas(MakeGlass(T, PageSwitcher, FMargin(40.f, 32.f, 40.f, 36.f), Select()));
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(ContentLeft, Edge, Edge, Edge));
	}
	{
		PracticeModal = BuildPracticeModal();
		PracticeModal->SetVisibility(ESlateVisibility::Collapsed);
		UCanvasPanelSlot* S = Root->AddChildToCanvas(PracticeModal);
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
	}
}

UFPGMenuButton* UFPGMenuWidget::MakeButton(UWidget* Content, TFunction<void()> OnClick,
	TFunction<bool()> IsSelected, TFunction<bool()> IsEnabled, EButtonKind Kind, const FMargin& ContentPadding)
{
	UFPGMenuButton* B = WidgetTree->ConstructWidget<UFPGMenuButton>();
	B->SetStyle(MakeButtonStyle(false, Kind == EButtonKind::Primary ? 1 : 0));
	if (UButtonSlot* S = Cast<UButtonSlot>(B->AddChild(Content)))
	{
		S->SetPadding(ContentPadding);
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Fill);
	}
	TWeakObjectPtr<UFPGMenuWidget> WeakThis(this);
	B->Bind([WeakThis, OnClick]()
	{
		if (OnClick) { OnClick(); }
		if (WeakThis.IsValid()) { WeakThis->Refresh(); }
	});

	FSelectable Sel;
	Sel.Button = B;
	Sel.IsSelected = MoveTemp(IsSelected);
	Sel.IsEnabled = MoveTemp(IsEnabled);
	Sel.Kind = Kind;
	Selectables.Add(MoveTemp(Sel));
	return B;
}

UTextBlock* UFPGMenuWidget::MakeDynText(TFunction<FText()> Getter, const FSlateFontInfo& InFont, const FLinearColor& Color)
{
	UTextBlock* W = MakeText(WidgetTree, FText::GetEmpty(), InFont, Color);
	DynTexts.Add({ W, MoveTemp(Getter) });
	return W;
}

UProgressBar* UFPGMenuWidget::MakeDynBar(TFunction<float()> Getter, const FLinearColor& Fill, float Height)
{
	UProgressBar* Bar = WidgetTree->ConstructWidget<UProgressBar>();
	FProgressBarStyle Style;
	Style.SetBackgroundImage(RoundedBrush(PlateDeep(), Height * 0.5f, Hex(TEXT("FFFFFF"), 0.22f), 1.f));
	Style.SetFillImage(RoundedBrush(FLinearColor::White, Height * 0.5f));
	Style.SetMarqueeImage(FSlateNoResource());
	Bar->SetWidgetStyle(Style);
	Bar->SetFillColorAndOpacity(Fill);
	DynBars.Add({ Bar, MoveTemp(Getter) });
	return Bar;
}

UWidget* UFPGMenuWidget::MakeHeader(const FText& Title, const FText& Sub)
{
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeText(WidgetTree, Title, Font(44.f, "Bold"), Ink()));
	V->AddChildToVerticalBox(MakeText(WidgetTree, Sub, Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 2.f, 0.f, 18.f));
	return V;
}

UWidget* UFPGMenuWidget::MakeSectionLabel(const FText& Label)
{
	UTextBlock* L = MakeText(WidgetTree, Label, Font(20.f, "Bold"), InkSub());
	return Sized(WidgetTree, L, 0.f, 36.f);
}

UWidget* UFPGMenuWidget::MakeTabs(const TArray<FText>& Labels, int32* Index)
{
	UHorizontalBox* H = WidgetTree->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < Labels.Num(); ++i)
	{
		UTextBlock* L = MakeText(WidgetTree, Labels[i], Font(22.f, "Bold"), Ink());
		L->SetJustification(ETextJustify::Center);
		UFPGMenuButton* B = MakeButton(L, [Index, i]() { *Index = i; }, [Index, i]() { return *Index == i; },
			nullptr, EButtonKind::Normal, FMargin(28.f, 10.f));
		H->AddChildToHorizontalBox(B)->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
	}
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(H)->SetPadding(FMargin(0.f, 0.f, 0.f, 20.f));
	return V;
}

UWidget* UFPGMenuWidget::MakeStepperRow(const FText& Label, TFunction<FText()> Value, TFunction<void(int32)> OnStep,
	TFunction<float()> Bar, TFunction<FText()> Note)
{
	UWidgetTree* T = WidgetTree;
	TWeakObjectPtr<UFPGMenuWidget> WeakThis(this);
	auto Step = [OnStep, WeakThis](int32 Dir) { if (OnStep) { OnStep(Dir); } if (WeakThis.IsValid()) { WeakThis->Commit(); } };

	UHorizontalBox* Row = T->ConstructWidget<UHorizontalBox>();

	UVerticalBox* Left = T->ConstructWidget<UVerticalBox>();
	Left->AddChildToVerticalBox(MakeText(T, Label, Font(24.f, "Medium"), Ink()));
	if (Note)
	{
		UTextBlock* N = MakeDynText(Note, Font(20.f), InkSub());
		N->SetAutoWrapText(true);
		Left->AddChildToVerticalBox(N);
	}
	UHorizontalBoxSlot* LS = Row->AddChildToHorizontalBox(Left);
	LS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	LS->SetVerticalAlignment(VAlign_Center);

	auto Arrow = [&](const TCHAR* Glyph, int32 Dir)
	{
		UTextBlock* A = MakeText(T, FText::FromString(Glyph), Font(30.f, "Bold"), Ink());
		A->SetJustification(ETextJustify::Center);
		UFPGMenuButton* B = MakeButton(A, [Step, Dir]() { Step(Dir); }, nullptr, nullptr, EButtonKind::Normal, FMargin(0.f, 2.f));
		// 막대가 있는 줄(볼륨 등)은 슬라이더 눈금음, 나머지는 설정 변경음 (docs/18 UI)
		B->SetClickSound(Bar ? EFPGSfx::UI_Slider_Tick_Digital : EFPGSfx::UI_Toggle);
		return Sized(T, B, 52.f, 52.f);
	};

	Row->AddChildToHorizontalBox(Arrow(TEXT("‹"), -1))->SetVerticalAlignment(VAlign_Center);

	UVerticalBox* Mid = T->ConstructWidget<UVerticalBox>();
	UTextBlock* V = MakeDynText(Value, Font(24.f, "Bold"), Ink());
	V->SetJustification(ETextJustify::Center);
	Mid->AddChildToVerticalBox(V)->SetHorizontalAlignment(HAlign_Center);
	if (Bar)
	{
		Mid->AddChildToVerticalBox(Sized(T, MakeDynBar(Bar, Boost(), 6.f), 0.f, 6.f))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	}
	Row->AddChildToHorizontalBox(Sized(T, Mid, 300.f, 0.f))->SetVerticalAlignment(VAlign_Center);

	Row->AddChildToHorizontalBox(Arrow(TEXT("›"), +1))->SetVerticalAlignment(VAlign_Center);

	UBorder* Plate = MakePlate(T, Row, FMargin(20.f, 10.f, 12.f, 10.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f));
	UVerticalBox* Wrap = T->ConstructWidget<UVerticalBox>();
	Wrap->AddChildToVerticalBox(Plate)->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	return Wrap;
}

// ── 출격 · 첫 출격 "조작 연습" 질문 (docs/09 §9.7) ───────────

void UFPGMenuWidget::Launch(bool bAskPractice)
{
	UFPGProfileSubsystem* P = Profiles();
	if (bAskPractice && P && !P->GetProfile()->bAskedPractice && !P->GetProfile()->bTutorialDone && P->GetProfile()->MatchesPlayed == 0)
	{
		if (PracticeModal) { PracticeModal->SetVisibility(ESlateVisibility::Visible); }
		return;
	}
	if (P) { P->GetProfile()->bAskedPractice = true; P->Save(); }
	if (UFPGGameFlowSubsystem* Flow = UFPGGameFlowSubsystem::Get(this)) { Flow->bLaunchedFromLobby = false; }
	AFPGFrontEndGameMode::LaunchMatch(this);
}

UWidget* UFPGMenuWidget::BuildPracticeModal()
{
	UWidgetTree* T = WidgetTree;
	UCanvasPanel* C = T->ConstructWidget<UCanvasPanel>();
	{
		UCanvasPanelSlot* S = C->AddChildToCanvas(MakeScrim(T, Hex(TEXT("030914"), 0.6f)));
		S->SetAnchors(FAnchors(0.f, 0.f, 1.f, 1.f));
		S->SetOffsets(FMargin(0.f));
	}
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("PracTitle", "처음 날아 보시나요?"), Font(40.f, "Bold"), Ink()));
	UTextBlock* Body = MakeText(T, LOCTEXT("PracBody", "조작 연습은 상대 없이 자유롭게 날며 조작을 익힙니다. 바로 출격해도 첫 판에는 화면 오른쪽에 조작 안내가 나옵니다."),
		Font(22.f), InkSub());
	Body->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Body)->SetPadding(FMargin(0.f, 8.f, 0.f, 24.f));
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	auto Btn = [&](const FText& Label, bool bPrimary, TFunction<void()> Fn)
	{
		UTextBlock* L = MakeText(T, Label, Font(26.f, "Bold"), bPrimary ? TextOnPrimary() : Ink());
		if (bPrimary) { L->SetShadowColorAndOpacity(FLinearColor::Transparent); }
		L->SetJustification(ETextJustify::Center);
		UHorizontalBoxSlot* S = H->AddChildToHorizontalBox(MakeButton(L, MoveTemp(Fn), nullptr, nullptr,
			bPrimary ? EButtonKind::Primary : EButtonKind::Normal, FMargin(28.f, 14.f)));
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetPadding(FMargin(0.f, 0.f, 12.f, 0.f));
	};
	Btn(LOCTEXT("PracYes", "조작 연습 (자유 비행)"), true, [this]()
	{
		if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->LastModeId = TEXT("SingleEndurance"); }
		Launch(false);
	});
	Btn(LOCTEXT("PracNo", "바로 출격"), false, [this]() { Launch(false); });
	V->AddChildToVerticalBox(H);
	UCanvasPanelSlot* S = C->AddChildToCanvas(Sized(T, MakeGlass(T, V, FMargin(44.f, 36.f), Climb(), 20.f), 860.f, 0.f));
	S->SetAnchors(FAnchors(0.5f, 0.5f));
	S->SetAlignment(FVector2D(0.5f, 0.5f));
	S->SetAutoSize(true);
	return C;
}

// ── 왼쪽: 워드마크 + 내비게이션 ───────────────────────────

UWidget* UFPGMenuWidget::BuildNav()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	// 게임 제목은 문자열 테이블(Content/Strings/FPGStrings.csv GAME_TITLE)에서만 읽습니다 — 코드·ID 에 넣지 마십시오.
	UTextBlock* Wordmark = MakeText(T, GameTitle(), Numeric(46.f), Ink());
	Wordmark->SetAutoWrapText(true);
	Wordmark->SetLineHeightPercentage(0.9f);
	// 메뉴 화면에는 부제를 넣지 않습니다 (사용자 결정 2026-12-05).
	V->AddChildToVerticalBox(Wordmark)->SetPadding(FMargin(0.f, 0.f, 0.f, 36.f));

	struct FNav { FText Label; FText Hint; EPage Page; };
	const FNav Items[] = {
		{ LOCTEXT("Nav_Play", "출격"),       LOCTEXT("NavHint_Play", "모드 · 맵 선택"),         EPage::Play },
		{ LOCTEXT("Nav_Solo", "개인 모드"), LOCTEXT("NavHint_Solo", "시나리오 · 챌린지"), EPage::Scenario },
		{ LOCTEXT("Nav_Lobby", "멀티플레이"), LOCTEXT("NavHint_Lobby", "방 목록 · 방 로비"),     EPage::Lobby },
		{ LOCTEXT("Nav_Pilot", "개인 설정"), LOCTEXT("NavHint_Pilot", "프로필 · 조종사 · 기체 · 로드아웃"), EPage::Pilot },
		{ LOCTEXT("Nav_Env", "환경 설정"),   LOCTEXT("NavHint_Env", "그래픽 · 사운드 · 조작"),   EPage::Env },
	};
	int32 Num = 1;
	for (const FNav& N : Items)
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(MakeText(T, FText::FromString(FString::Printf(TEXT("%02d"), Num++)), Numeric(22.f), Select()))
			->SetPadding(FMargin(0.f, 4.f, 16.f, 0.f));
		UVerticalBox* L = T->ConstructWidget<UVerticalBox>();
		L->AddChildToVerticalBox(MakeText(T, N.Label, Font(30.f, "Bold"), Ink()));
		L->AddChildToVerticalBox(MakeText(T, N.Hint, Font(20.f), InkSub()));
		H->AddChildToHorizontalBox(L);
		const EPage P = N.Page;
		V->AddChildToVerticalBox(MakeButton(H, [this, P]() { Page = P; }, [this, P]() { return Page == P; },
			nullptr, EButtonKind::Normal, FMargin(20.f, 14.f)))->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));
	}

	UTextBlock* Quit = MakeText(T, LOCTEXT("Nav_Quit", "게임 종료"), Font(24.f, "Medium"), InkSub());
	V->AddChildToVerticalBox(MakeButton(Quit, [this]()
	{
		UKismetSystemLibrary::QuitGame(this, GetOwningPlayer(), EQuitPreference::Quit, false);
	}, nullptr, nullptr, EButtonKind::Normal, FMargin(20.f, 10.f)))->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	return V;
}

UWidget* UFPGMenuWidget::BuildPilotCard()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("PilotCardTitle", "조종사"), Font(20.f, "Medium"), InkSub()));
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		const FString Name = P ? P->GetProfile()->PilotName : FString();
		return Name.IsEmpty() ? LOCTEXT("NoCallsign", "콜사인 미설정") : FText::FromString(Name);
	}, Font(32.f, "Bold"), Ink()));
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		const FFPGPilotRow* Row = (P && Registry()) ? Registry()->FindPilot(P->GetProfile()->PilotId) : nullptr;
		return Row ? FText::Format(LOCTEXT("PilotCardPilot", "{0} · {1}"), FText::FromString(Row->Callsign), FText::FromString(Row->DisplayName)) : FText::GetEmpty();
	}, Font(20.f, "Medium"), Ink()));
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		const FName Id = P ? P->GetProfile()->AircraftId : NAME_None;
		const FFPGAircraftRow* Row = Registry() ? Registry()->FindAircraft(Id) : nullptr;
		return FText::Format(LOCTEXT("PilotCardAircraft", "{0} · {1}"), AircraftName(Id), AircraftRole(Row));
	}, Font(22.f, "Medium"), Select()));
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		return P ? FText::Format(LOCTEXT("PilotCardLevel", "Lv.{0}  ·  Sky Coin {1}"), FText::AsNumber(P->GetLevel()), FText::AsNumber(P->GetProfile()->SkyCoin))
			: FText::GetEmpty();
	}, Font(20.f, "Medium"), InkSub()));
	V->AddChildToVerticalBox(Sized(T, MakeDynBar([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		int64 Into = 0, Need = 0;
		return P ? P->GetLevelProgress(Into, Need) : 0.f;
	}, Boost(), 4.f), 0.f, 4.f))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	return MakeGlass(T, V, FMargin(22.f, 16.f, 22.f, 18.f), Climb(), 14.f);
}

// ── 출격 ─────────────────────────────────────────────────

UWidget* UFPGMenuWidget::BuildPlayPage()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeHeader(LOCTEXT("PlayTitle", "출격"), LOCTEXT("PlaySub", "모드와 맵을 고르고 출격하십시오.")));

	// 모드 카드 (DT_Mode)
	V->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("SecMode", "게임 모드")));
	UUniformGridPanel* Grid = T->ConstructWidget<UUniformGridPanel>();
	Grid->SetSlotPadding(FMargin(0.f, 0.f, 14.f, 14.f));
	Grid->SetMinDesiredSlotHeight(176.f);
	const UFPGDataRegistry* Reg = Registry();
	for (int32 i = 0; i < ModeIds.Num(); ++i)
	{
		const FName Id = ModeIds[i];
		const FFPGModeRow* Row = Reg ? Reg->FindMode(Id) : nullptr;
		const bool bPlayable = IsModePlayable(Id);
		const bool bMulti = Row && Row->TeamCountMax > 0;

		UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Top = T->ConstructWidget<UHorizontalBox>();
		Top->AddChildToHorizontalBox(MakeText(T, ModeCategory(Id, Row), Font(20.f, "Medium"), InkSub()))
			->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		const FText Badge = bPlayable ? LOCTEXT("BadgeReady", "플레이 가능")
			: (bMulti ? LOCTEXT("BadgeM3", "멀티 · M3") : LOCTEXT("BadgeSoon", "준비 중"));
		Top->AddChildToHorizontalBox(MakeText(T, Badge, Font(20.f, "Bold"), bPlayable ? Poi() : HpDamaged()));
		C->AddChildToVerticalBox(Top);
		C->AddChildToVerticalBox(MakeText(T, ModeName(Id), Font(32.f, "Bold"), Ink()))->SetPadding(FMargin(0.f, 2.f, 0.f, 4.f));
		UTextBlock* D = MakeText(T, ModeDesc(Id), Font(20.f), InkSub());
		D->SetAutoWrapText(true);
		C->AddChildToVerticalBox(D)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		C->AddChildToVerticalBox(MakeText(T, ModeRules(Row), Font(20.f, "Medium"), Ink()))->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));

		UFPGMenuButton* B = MakeButton(C, [this, Id]()
		{
			if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->LastModeId = Id; Commit(); }
		}, [this, Id]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->GetProfile()->LastModeId == Id; },
			nullptr, EButtonKind::Normal, FMargin(20.f, 14.f));
		UUniformGridSlot* S = Grid->AddChildToUniformGrid(B, i / 3, i % 3);
		S->SetHorizontalAlignment(HAlign_Fill);
		S->SetVerticalAlignment(VAlign_Fill);
	}
	V->AddChildToVerticalBox(Grid);

	// 맵 (DT_MapLayout)
	V->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("SecMap", "맵")))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	UHorizontalBox* MapRow = T->ConstructWidget<UHorizontalBox>();
	for (int32 i = 0; i < MapIds.Num(); ++i)
	{
		const FName Id = MapIds[i];
		UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
		UImage* Swatch = T->ConstructWidget<UImage>();
		Swatch->SetBrush(RoundedBrush(MapColors[i], 3.f));
		C->AddChildToVerticalBox(Sized(T, Swatch, 0.f, 6.f))->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
		C->AddChildToVerticalBox(MakeText(T, MapName(Id, MapLabels[i]), Font(26.f, "Bold"), Ink()));
		C->AddChildToVerticalBox(MakeText(T, FText::FromString(MapLabels[i]), Font(20.f), InkSub()));
		UFPGMenuButton* B = MakeButton(C, [this, Id]()
		{
			if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->LastMapId = Id; Commit(); }
		}, [this, Id]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->GetProfile()->LastMapId == Id; },
			nullptr, EButtonKind::Normal, FMargin(18.f, 14.f));
		UHorizontalBoxSlot* S = MapRow->AddChildToHorizontalBox(B);
		S->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		S->SetPadding(FMargin(0.f, 0.f, i + 1 < MapIds.Num() ? 14.f : 0.f, 0.f));
	}
	V->AddChildToVerticalBox(MapRow);

	// 아래: 봇 수 · 출격 버튼
	V->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UHorizontalBox* Bottom = T->ConstructWidget<UHorizontalBox>();
	{
		// 봇 수 — 멀티 인원 2~10 (docs/01) 에 맞춰 상대 1~9 기.
		UWidget* Bots = MakeStepperRow(LOCTEXT("Bots", "상대 봇"),
			[this]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				if (!P || !IsBattleMode(P->GetProfile()->LastModeId)) { return LOCTEXT("BotsNA", "—"); }
				return FText::Format(LOCTEXT("BotsFmt", "{0} 기"), FText::AsNumber(P->GetProfile()->BotCount));
			},
			[this](int32 Dir)
			{
				UFPGProfileSubsystem* P = Profiles();
				if (P && IsBattleMode(P->GetProfile()->LastModeId))
				{
					P->GetProfile()->BotCount = FMath::Clamp(P->GetProfile()->BotCount + Dir, 1, 9);
				}
			}, nullptr,
			[this]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				return P && IsBattleMode(P->GetProfile()->LastModeId)
					? LOCTEXT("BotsNote", "전투 모드에서 함께 날 상대 수")
					: LOCTEXT("BotsNoteNA", "전투 모드에서만 정합니다");
			});
		auto IsTeam = [this]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->GetProfile()->LastModeId == TEXT("BattleTeam"); };
		UVerticalBox* BotCol = T->ConstructWidget<UVerticalBox>();
		BotCol->AddChildToVerticalBox(ShowIf(Bots, [IsTeam]() { return !IsTeam(); }));

		// 팀전 (D-68) — 방 없이 봇과 팀 구성: 팀 인원(나 포함) · 내 역할. 아군 봇 N−1 · 적 봇 N.
		//   인원 상한은 DT_Mode(BattleTeam).TeamSize (P5), 2 미만은 아군이 없어 팀전이 아니므로 2 부터.
		auto MaxTeam = [this]()
		{
			const UFPGDataRegistry* R = Registry();
			const FFPGModeRow* M = R ? R->FindMode(TEXT("BattleTeam")) : nullptr;
			return (M && M->TeamSize > 0) ? M->TeamSize : 5;
		};
		UWidget* TeamRow = MakeStepperRow(LOCTEXT("TeamSize", "팀 구성"),
			[this, MaxTeam]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				const int32 N = P ? FMath::Clamp(P->GetProfile()->TeamBattleSize, 2, MaxTeam()) : 5;
				return FText::Format(LOCTEXT("TeamSizeFmt", "{0} : {0}"), FText::AsNumber(N));
			},
			[this, MaxTeam](int32 Dir)
			{
				if (UFPGProfileSubsystem* P = Profiles())
				{
					P->GetProfile()->TeamBattleSize = FMath::Clamp(FMath::Clamp(P->GetProfile()->TeamBattleSize, 2, MaxTeam()) + Dir, 2, MaxTeam());
				}
			}, nullptr,
			[this, MaxTeam]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				const int32 N = P ? FMath::Clamp(P->GetProfile()->TeamBattleSize, 2, MaxTeam()) : 5;
				return FText::Format(LOCTEXT("TeamSizeNote", "아군 봇 {0} · 적 봇 {1}"), FText::AsNumber(N - 1), FText::AsNumber(N));
			});
		BotCol->AddChildToVerticalBox(ShowIf(TeamRow, IsTeam));

		UWidget* RoleRow = MakeStepperRow(LOCTEXT("TeamRole", "내 역할"),
			[this]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				const UFPGDataRegistry* R = Registry();
				const FFPGTeamRoleRow* Row = (P && R && !P->GetProfile()->TeamBattleRole.IsNone()) ? R->FindTeamRole(P->GetProfile()->TeamBattleRole) : nullptr;
				return Row ? FText::FromString(Row->DisplayName) : LOCTEXT("RoleAuto", "자동");
			},
			[this](int32 Dir)
			{
				UFPGProfileSubsystem* P = Profiles();
				const UFPGDataRegistry* R = Registry();
				if (!P || !R) { return; }
				// 자동 → 역할들(DT_TeamRole.Order 순) → 자동 … 으로 돕니다.
				TArray<FName> Choices = R->GetTeamRoleIds();
				Choices.Insert(NAME_None, 0);
				const int32 Cur = FMath::Max(0, Choices.IndexOfByKey(P->GetProfile()->TeamBattleRole));
				P->GetProfile()->TeamBattleRole = Choices[(Cur + Dir + Choices.Num()) % Choices.Num()];
			}, nullptr,
			[this]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				const UFPGDataRegistry* R = Registry();
				const FFPGTeamRoleRow* Row = (P && R && !P->GetProfile()->TeamBattleRole.IsNone()) ? R->FindTeamRole(P->GetProfile()->TeamBattleRole) : nullptr;
				if (!Row) { return LOCTEXT("RoleAutoNote", "남은 역할을 받음"); }
				return Row->CanCapture ? LOCTEXT("RoleCapNote", "골인 가능 역할") : FText::FromString(Row->Callsign);
			});
		BotCol->AddChildToVerticalBox(ShowIf(RoleRow, IsTeam));

		Bottom->AddChildToHorizontalBox(Sized(T, BotCol, 640.f, 0.f))->SetVerticalAlignment(VAlign_Bottom);
		Bottom->AddChildToHorizontalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

		UVerticalBox* LaunchCol = T->ConstructWidget<UVerticalBox>();
		UTextBlock* Reason = MakeDynText([this]()
		{
			const UFPGProfileSubsystem* P = Profiles();
			if (!P) { return FText::GetEmpty(); }
			const UFPGProfileSave* S = P->GetProfile();
			if (!IsModePlayable(S->LastModeId)) { return LOCTEXT("LaunchBlocked", "이 모드는 아직 시작할 수 없습니다"); }
			const int32 MapIdx = MapIds.IndexOfByKey(S->LastMapId);
			const FText Map = MapIdx != INDEX_NONE ? MapName(S->LastMapId, MapLabels[MapIdx]) : FText::FromName(S->LastMapId);
			if (S->LastModeId == TEXT("SingleEndurance"))
			{
				return FText::Format(LOCTEXT("LaunchFree", "{0} · {1} — 자유 비행 (기록 규칙은 개발 중)"), Map, AircraftName(S->AircraftId));
			}
			if (S->LastModeId == TEXT("BattleTeam"))
			{
				const FFPGModeRow* M = Registry() ? Registry()->FindMode(TEXT("BattleTeam")) : nullptr;
				const int32 N = FMath::Clamp(S->TeamBattleSize, 2, (M && M->TeamSize > 0) ? M->TeamSize : 5);
				return FText::Format(LOCTEXT("LaunchTeam", "{0} {1}:{1} · {2} · {3} — 봇과 팀 구성"), ModeName(S->LastModeId), FText::AsNumber(N), Map, AircraftName(S->AircraftId));
			}
			return FText::Format(LOCTEXT("LaunchInfo", "{0} · {1} · {2}"), ModeName(S->LastModeId), Map, AircraftName(S->AircraftId));
		}, Font(20.f), InkSub());
		Reason->SetJustification(ETextJustify::Right);
		LaunchCol->AddChildToVerticalBox(Reason)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));

		UHorizontalBox* LH = T->ConstructWidget<UHorizontalBox>();
		UTextBlock* LT = MakeText(T, LOCTEXT("Launch", "출격"), Font(36.f, "Bold"), TextOnPrimary());
		LT->SetShadowColorAndOpacity(FLinearColor::Transparent);
		LH->AddChildToHorizontalBox(LT)->SetVerticalAlignment(VAlign_Center);
		UTextBlock* LK = MakeText(T, FText::FromString(TEXT("  ›")), Font(36.f, "Bold"), TextOnPrimary());
		LK->SetShadowColorAndOpacity(FLinearColor::Transparent);
		LH->AddChildToHorizontalBox(LK)->SetVerticalAlignment(VAlign_Center);
		UFPGMenuButton* LaunchBtn = MakeButton(LH, [this]()
		{
			Commit();
			Launch(/*bAskPractice=*/true);
		}, nullptr, [this]() { const UFPGProfileSubsystem* P = Profiles(); return P && IsModePlayable(P->GetProfile()->LastModeId); },
			EButtonKind::Primary, FMargin(56.f, 14.f));
		LaunchCol->AddChildToVerticalBox(LaunchBtn)->SetHorizontalAlignment(HAlign_Right);
		Bottom->AddChildToHorizontalBox(LaunchCol)->SetVerticalAlignment(VAlign_Bottom);
	}
	V->AddChildToVerticalBox(Bottom);
	return V;
}

// ── 개인 모드 (D-74) — 시나리오 | 챌린지 ─────────────────────

UWidget* UFPGMenuWidget::BuildSoloPage()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>(UVerticalBox::StaticClass(), TEXT("SoloPage"));
	V->AddChildToVerticalBox(MakeTabs({ LOCTEXT("Tab_Scenario", "시나리오"), LOCTEXT("Tab_Challenge", "챌린지 · 명예의 전당") }, &SoloTab));
	SoloSwitcher = T->ConstructWidget<UWidgetSwitcher>();
	ScenarioPage = CreateWidget<UFPGScenarioMenuWidget>(this, UFPGScenarioMenuWidget::StaticClass());
	SoloSwitcher->AddChild(ScenarioPage);
	ChallengePage = CreateWidget<UFPGChallengeMenuWidget>(this, UFPGChallengeMenuWidget::StaticClass());
	SoloSwitcher->AddChild(ChallengePage);
	V->AddChildToVerticalBox(SoloSwitcher)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return V;
}

// ── 개인 설정 ─────────────────────────────────────────────

UWidget* UFPGMenuWidget::BuildPilotPage()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeHeader(LOCTEXT("PilotTitle", "개인 설정"), LOCTEXT("PilotSub", "콜사인 · 조종사 · 기체 · 로드아웃은 이 PC 에 저장됩니다.")));
	V->AddChildToVerticalBox(MakeTabs({ LOCTEXT("Tab_Profile", "프로필"), LOCTEXT("Tab_PilotSel", "조종사"), LOCTEXT("Tab_Aircraft", "기체"), LOCTEXT("Tab_Loadout", "로드아웃"), LOCTEXT("Tab_Squadron", "부대") }, &PilotTab));
	PilotSwitcher = T->ConstructWidget<UWidgetSwitcher>();
	PilotSwitcher->AddChild(BuildProfileTab());
	PilotSwitcher->AddChild(BuildPilotSelectTab());
	PilotSwitcher->AddChild(BuildAircraftTab());
	PilotSwitcher->AddChild(BuildLoadoutTab());
	PilotSwitcher->AddChild(BuildSquadronTab());
	V->AddChildToVerticalBox(PilotSwitcher)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return V;
}

UWidget* UFPGMenuWidget::BuildProfileTab()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	V->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("Callsign", "콜사인")));
	CallsignBox = MakeInputBox(LOCTEXT("CallsignHint", "콜사인을 입력하고 Enter"), 28.f);
	if (const UFPGProfileSubsystem* P = Profiles()) { CallsignBox->SetText(FText::FromString(P->GetProfile()->PilotName)); }
	CallsignBox->OnTextCommitted.AddUniqueDynamic(this, &UFPGMenuWidget::HandleCallsignCommitted);
	V->AddChildToVerticalBox(Sized(T, CallsignBox, 560.f, 0.f))->SetHorizontalAlignment(HAlign_Left);
	V->AddChildToVerticalBox(MakeText(T, LOCTEXT("CallsignNote", "킬 피드와 결과 화면에 표시됩니다. 최대 16자."), Font(20.f), InkSub()))
		->SetPadding(FMargin(0.f, 8.f, 0.f, 28.f));

	V->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("Record", "기록")));
	auto InfoRow = [&](const FText& Label, TFunction<FText()> Value)
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, Label, Font(22.f, "Medium"), InkSub()), 240.f, 0.f));
		H->AddChildToHorizontalBox(MakeDynText(MoveTemp(Value), Font(22.f, "Bold"), Ink()));
		V->AddChildToVerticalBox(MakePlate(T, H, FMargin(20.f, 12.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f)))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
	};
	InfoRow(LOCTEXT("Info_Aircraft", "탑승 기체"), [this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		return P ? AircraftName(P->GetProfile()->AircraftId) : FText::GetEmpty();
	});
	InfoRow(LOCTEXT("Info_Level", "조종사 레벨"), [this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		if (!P) { return FText::GetEmpty(); }
		int64 Into = 0, Need = 0;
		P->GetLevelProgress(Into, Need);
		return Need > 0
			? FText::Format(LOCTEXT("Info_LevelFmt", "Lv.{0}  ·  다음 레벨까지 {1} XP"), FText::AsNumber(P->GetLevel()), FText::AsNumber(Need - Into))
			: FText::Format(LOCTEXT("Info_LevelMax", "Lv.{0}  ·  최고 레벨"), FText::AsNumber(P->GetLevel()));
	});
	InfoRow(LOCTEXT("Info_Coin", "Sky Coin"), [this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		return P ? FText::AsNumber(P->GetProfile()->SkyCoin) : FText::GetEmpty();
	});
	InfoRow(LOCTEXT("Info_Matches", "전적"), [this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		return P ? FText::Format(LOCTEXT("Info_MatchesFmt", "{0}판 · 1위 {1}회 · 격추 {2}"), FText::AsNumber(P->GetProfile()->MatchesPlayed),
			FText::AsNumber(P->GetProfile()->Wins), FText::AsNumber(P->GetProfile()->TotalKills)) : FText::GetEmpty();
	});
	InfoRow(LOCTEXT("Info_Best", "거리 도전 최고 기록"), []() { return LOCTEXT("Info_BestNA", "— (기록 저장은 M2)"); });
	return V;
}

void UFPGMenuWidget::HandleCallsignCommitted(const FText& Text, ETextCommit::Type Method)
{
	UFPGProfileSubsystem* P = Profiles();
	if (!P) { return; }
	FString Name = Text.ToString().TrimStartAndEnd().Left(16);
	P->GetProfile()->PilotName = Name;
	if (CallsignBox) { CallsignBox->SetText(FText::FromString(Name)); }
	Commit();
}

// ── 조종사 탭 (D-34) ──────────────────────────────────────
// 왼쪽: 조종사 8명 · 가운데: 3D 미리보기(드래그 회전 · 휠 전신/얼굴) · 오른쪽: 헬멧 · 비행복
// 🔴 P8 — 조종사·장비는 외형만 바꿉니다. 이 탭에 스탯을 보여 주지 마십시오.

UWidget* UFPGMenuWidget::BuildPilotSelectTab()
{
	UWidgetTree* T = WidgetTree;
	const UFPGDataRegistry* Reg = Registry();
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

	auto Swatch = [T](const FLinearColor& C, float W, float Hgt)
	{
		return Sized(T, MakePlate(T, T->ConstructWidget<USpacer>(), FMargin(0.f), C, 4.f, Hex(TEXT("FFFFFF"), 0.25f), 1.f), W, Hgt);
	};
	auto PilotColor = [Reg](FName Id)
	{
		const FFPGPilotRow* Row = Reg ? Reg->FindPilot(Id) : nullptr;
		return Row ? FPGPilotAppearance::ParseGearColor(Row->SignatureColor, Ink(), Ink()) : Ink();
	};

	// ── 왼쪽: 조종사 목록 (2열) + 정보 + 선택 버튼 ──
	UVerticalBox* L = T->ConstructWidget<UVerticalBox>();
	UUniformGridPanel* Grid = T->ConstructWidget<UUniformGridPanel>();
	Grid->SetSlotPadding(FMargin(0.f, 0.f, 8.f, 8.f));
	for (int32 i = 0; i < PilotIds.Num(); ++i)
	{
		const FName Id = PilotIds[i];
		const FFPGPilotRow* Row = Reg ? Reg->FindPilot(Id) : nullptr;
		UHorizontalBox* C = T->ConstructWidget<UHorizontalBox>();
		C->AddChildToHorizontalBox(Swatch(PilotColor(Id), 6.f, 44.f))->SetPadding(FMargin(0.f, 0.f, 10.f, 0.f));
		UVerticalBox* Txt = T->ConstructWidget<UVerticalBox>();
		Txt->AddChildToVerticalBox(MakeText(T, FText::FromString(Row ? Row->Callsign : Id.ToString()), Font(24.f, "Bold"), Ink()));
		Txt->AddChildToVerticalBox(MakeDynText([this, Id, Row]()
		{
			const UFPGProfileSubsystem* P = Profiles();
			if (P && P->GetProfile()->PilotId == Id) { return LOCTEXT("PilotInUse", "출격 조종사"); }
			if (P && !P->IsPilotUnlocked(Id)) { return FText::Format(LOCTEXT("PilotLocked", "잠김 Lv.{0}"), FText::AsNumber(Row ? Row->UnlockLevel : 0)); }
			return FText::FromString(Row ? Row->DisplayName : FString());
		}, Font(18.f), InkSub()));
		C->AddChildToHorizontalBox(Txt)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UFPGMenuButton* B = MakeButton(C, [this, Id]() { InspectPilot = Id; }, [this, Id]() { return InspectPilot == Id; },
			nullptr, EButtonKind::Normal, FMargin(12.f, 8.f));
		Grid->AddChildToUniformGrid(B, i / 2, i % 2)->SetHorizontalAlignment(HAlign_Fill);
	}
	L->AddChildToVerticalBox(Grid);

	L->AddChildToVerticalBox(MakeDynText([this]()
	{
		const FFPGPilotRow* Row = Registry() ? Registry()->FindPilot(InspectPilot) : nullptr;
		return Row ? FText::FromString(Row->DisplayName) : FText::GetEmpty();
	}, Font(30.f, "Bold"), Ink()))->SetPadding(FMargin(4.f, 14.f, 0.f, 0.f));
	L->AddChildToVerticalBox(MakeDynText([this]()
	{
		const FFPGPilotRow* Row = Registry() ? Registry()->FindPilot(InspectPilot) : nullptr;
		return Row ? FText::Format(LOCTEXT("PilotPair", "짝 기체 {0} · 외형만 바뀝니다 (능력치 없음)"), AircraftName(Row->PairAircraft)) : FText::GetEmpty();
	}, Font(18.f), InkSub()))->SetPadding(FMargin(4.f, 2.f, 0.f, 0.f));
	L->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	UTextBlock* UseT = MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		if (P && P->GetProfile()->PilotId == InspectPilot) { return LOCTEXT("PilotUsing", "출격 조종사"); }
		if (P && !P->IsPilotUnlocked(InspectPilot)) { return LOCTEXT("PilotUseLocked", "잠김"); }
		return LOCTEXT("PilotUse", "이 조종사로 출격");
	}, Font(26.f, "Bold"), TextOnPrimary());
	UseT->SetShadowColorAndOpacity(FLinearColor::Transparent);
	UseT->SetJustification(ETextJustify::Center);
	L->AddChildToVerticalBox(MakeButton(UseT, [this]()
	{
		if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->PilotId = InspectPilot; Commit(); }
	}, nullptr, [this]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->GetProfile()->PilotId != InspectPilot && P->IsPilotUnlocked(InspectPilot); },
		EButtonKind::Primary, FMargin(24.f, 12.f)));
	UHorizontalBoxSlot* LS = H->AddChildToHorizontalBox(Sized(T, L, 400.f, 0.f));
	LS->SetPadding(FMargin(0.f, 0.f, 20.f, 0.f));

	// ── 가운데: 3D 미리보기 ──
	UVerticalBox* M = T->ConstructWidget<UVerticalBox>();
	PilotPreview = CreateWidget<UFPGPilotPreview>(this, UFPGPilotPreview::StaticClass());
	PilotPreview->OnViewChanged = [this]() { Refresh(); };
	UScaleBox* Fit = T->ConstructWidget<UScaleBox>();
	Fit->SetStretch(EStretch::ScaleToFit);
	Fit->AddChild(PilotPreview);
	UVerticalBoxSlot* PS = M->AddChildToVerticalBox(Fit);
	PS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	PS->SetHorizontalAlignment(HAlign_Center);
	UHorizontalBox* ViewRow = T->ConstructWidget<UHorizontalBox>();
	auto ViewBtn = [this, T, ViewRow](const FText& Label, bool bClose)
	{
		ViewRow->AddChildToHorizontalBox(MakeButton(MakeText(T, Label, Font(20.f, "Medium"), Ink()),
			[this, bClose]() { if (AFPGPilotStudio* S = AFPGPilotStudio::Get(GetWorld())) { S->SetCloseUp(bClose); } Refresh(); },
			[this, bClose]() { const AFPGPilotStudio* S = PilotPreview ? PilotPreview->GetStudio() : nullptr; return S && S->IsCloseUp() == bClose; },
			nullptr, EButtonKind::Normal, FMargin(16.f, 6.f)))->SetPadding(FMargin(0.f, 0.f, 8.f, 0.f));
	};
	ViewBtn(LOCTEXT("ViewBody", "전신"), false);
	ViewBtn(LOCTEXT("ViewFace", "얼굴"), true);
	ViewRow->AddChildToHorizontalBox(MakeDynText([this]()
	{
		const AFPGPilotStudio* S = PilotPreview ? PilotPreview->GetStudio() : nullptr;
		return (S && S->IsMissing()) ? LOCTEXT("PilotMissing", "이 PC 에 조종사 모델이 없습니다 (메타휴먼 빌드 필요)")
			: LOCTEXT("PilotDrag", "드래그해서 돌리기 · 휠로 확대");
	}, Font(18.f), InkSub()))->SetVerticalAlignment(VAlign_Center);
	M->AddChildToVerticalBox(ViewRow)->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
	H->AddChildToHorizontalBox(MakePlate(T, M, FMargin(12.f), Hex(TEXT("0A1A2E"), 0.40f), 14.f, Hex(TEXT("FFFFFF"), 0.08f)))
		->SetSize(FSlateChildSize(ESlateSizeRule::Fill));

	// ── 오른쪽: 헬멧 · 비행복 ──
	UVerticalBox* R = T->ConstructWidget<UVerticalBox>();
	auto GearList = [this, T, Reg, R, Swatch](const FText& Title, const TArray<FName>& Ids)
	{
		R->AddChildToVerticalBox(MakeSectionLabel(Title));
		UUniformGridPanel* G = T->ConstructWidget<UUniformGridPanel>();
		G->SetSlotPadding(FMargin(0.f, 0.f, 6.f, 6.f));
		for (int32 i = 0; i < Ids.Num(); ++i)
		{
			const FName Id = Ids[i];
			const FFPGPilotGearRow* Row = Reg ? Reg->FindPilotGear(Id) : nullptr;
			UHorizontalBox* C = T->ConstructWidget<UHorizontalBox>();
			const bool bHasMesh = Row && !Row->MeshPath.IsEmpty();
			// 견본색은 조종사와 무관한 대표색 (PILOT 이면 흰색)
			const FLinearColor Sw = bHasMesh ? FPGPilotAppearance::ParseGearColor(Row->Color1, Ink(), Ink()) : Hex(TEXT("FFFFFF"), 0.f);
			C->AddChildToHorizontalBox(Swatch(Sw, 18.f, 18.f))->SetVerticalAlignment(VAlign_Center);
			UTextBlock* N = MakeText(T, FText::FromString(Row ? Row->DisplayName : Id.ToString()), Font(18.f, "Medium"), Ink());
			C->AddChildToHorizontalBox(N)->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			UFPGMenuButton* B = MakeButton(C, [this, Id]()
			{
				if (UFPGProfileSubsystem* P = Profiles()) { P->SetPilotGear(InspectPilot, Id); Commit(); }
			}, [this, Id, Row]()
			{
				const UFPGProfileSubsystem* P = Profiles();
				if (!P || !Row) { return false; }
				const FFPGPilotOutfit O = P->GetOutfit(InspectPilot);
				return (Row->Slot == TEXT("Helmet") ? O.HelmetId : O.SuitId) == Id;
			}, [this, Id]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->IsPilotGearUnlocked(Id); },
				EButtonKind::Normal, FMargin(10.f, 7.f));
			G->AddChildToUniformGrid(B, i / 2, i % 2)->SetHorizontalAlignment(HAlign_Fill);
		}
		R->AddChildToVerticalBox(G)->SetPadding(FMargin(0.f, 6.f, 0.f, 14.f));
	};
	GearList(LOCTEXT("GearHelmet", "헬멧"), HelmetIds);
	GearList(LOCTEXT("GearSuit", "비행복"), SuitIds);
	UTextBlock* Note = MakeText(T, LOCTEXT("GearNote", "장비는 조종사마다 따로 저장됩니다. 외형만 바뀌고 능력치는 같습니다."), Font(18.f), InkSub());
	Note->SetAutoWrapText(true);
	R->AddChildToVerticalBox(Note);
	H->AddChildToHorizontalBox(Sized(T, R, 440.f, 0.f))->SetPadding(FMargin(20.f, 0.f, 0.f, 0.f));
	return H;
}

void UFPGMenuWidget::SyncPilotStudio()
{
	// 팀전 출격 준비 화면(로비)이 같은 스튜디오를 쓰는 동안에는 손대지 않습니다 (D-37).
	if (const UFPGRoomSubsystem* Room = UFPGRoomSubsystem::Get(this); Room && Room->IsInRoom() && Room->GetState().Lock == EFPGRoomLock::Selecting)
	{
		return;
	}
	const bool bVisible = Page == EPage::Pilot && PilotTab == PilotTabIndex && PilotPreview;
	AFPGPilotStudio* Studio = bVisible ? AFPGPilotStudio::Get(GetWorld()) : (PilotPreview ? PilotPreview->GetStudio() : nullptr);
	if (!Studio) { return; }
	Studio->SetLive(bVisible);
	if (!bVisible) { return; }
	if (PilotPreview->GetStudio() != Studio) { PilotPreview->SetStudio(Studio); }

	const UFPGProfileSubsystem* P = Profiles();
	if (!P) { return; }
	const FFPGPilotOutfit O = P->GetOutfit(InspectPilot);
	const FString Key = FString::Printf(TEXT("%s|%s|%s"), *InspectPilot.ToString(), *O.HelmetId.ToString(), *O.SuitId.ToString());
	if (Key == StudioShown) { return; }
	StudioShown = Key;
	Studio->ShowPilot(InspectPilot, O);
}

UWidget* UFPGMenuWidget::BuildAircraftTab()
{
	UWidgetTree* T = WidgetTree;
	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
	const UFPGDataRegistry* Reg = Registry();

	// 왼쪽: 격납고 목록 (2열)
	UUniformGridPanel* List = T->ConstructWidget<UUniformGridPanel>();
	List->SetSlotPadding(FMargin(0.f, 0.f, 10.f, 10.f));
	for (int32 i = 0; i < HangarAircraft.Num(); ++i)
	{
		const FName Id = HangarAircraft[i];
		const FFPGAircraftRow* Row = Reg ? Reg->FindAircraft(Id) : nullptr;
		UVerticalBox* C = T->ConstructWidget<UVerticalBox>();
		UHorizontalBox* Top = T->ConstructWidget<UHorizontalBox>();
		Top->AddChildToHorizontalBox(MakeText(T, AircraftName(Id), Font(26.f, "Bold"), Ink()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Top->AddChildToHorizontalBox(MakeDynText([this, Id]()
		{
			const UFPGProfileSubsystem* P = Profiles();
			if (P && P->GetProfile()->AircraftId == Id) { return LOCTEXT("Boarded", "탑승"); }
			if (P && !P->IsAircraftUnlocked(Id)) { return FText::Format(LOCTEXT("LockedLv", "잠김 Lv.{0}"), FText::AsNumber(P->GetUnlockLevel(Id))); }
			return FText::GetEmpty();
		}, Font(20.f, "Bold"), Poi()))->SetVerticalAlignment(VAlign_Center);
		C->AddChildToVerticalBox(Top);
		const FText Unlock = (!Row || Row->UnlockLevel <= 0) ? LOCTEXT("UnlockBase", "기본")
			: FText::Format(LOCTEXT("UnlockLv", "레벨 {0}"), FText::AsNumber(Row->UnlockLevel));
		C->AddChildToVerticalBox(MakeText(T, FText::Format(LOCTEXT("ListSub", "{0} · {1}"), AircraftRole(Row), Unlock), Font(20.f), InkSub()));
		UFPGMenuButton* B = MakeButton(C, [this, Id]() { InspectAircraft = Id; }, [this, Id]() { return InspectAircraft == Id; },
			nullptr, EButtonKind::Normal, FMargin(16.f, 10.f));
		UUniformGridSlot* S = List->AddChildToUniformGrid(B, i / 2, i % 2);
		S->SetHorizontalAlignment(HAlign_Fill);
	}
	UHorizontalBoxSlot* ListSlot = H->AddChildToHorizontalBox(Sized(T, List, 520.f, 0.f));
	ListSlot->SetPadding(FMargin(0.f, 0.f, 24.f, 0.f));
	ListSlot->SetVerticalAlignment(VAlign_Top);

	// 오른쪽: 상세
	UVerticalBox* D = T->ConstructWidget<UVerticalBox>();
	D->AddChildToVerticalBox(MakeDynText([this]() { return AircraftName(InspectAircraft); }, Font(48.f, "Bold"), Ink()));
	D->AddChildToVerticalBox(MakeDynText([this]()
	{
		const FFPGAircraftRow* Row = Registry() ? Registry()->FindAircraft(InspectAircraft) : nullptr;
		return Row ? FText::Format(LOCTEXT("DetailSub", "{0} · HP {1} · 아이템 슬롯 {2}"), AircraftRole(Row),
			FText::AsNumber(FMath::RoundToInt(Row->BaseHP)), FText::AsNumber(2 + Row->ExtraItemSlots)) : FText::GetEmpty();
	}, Font(22.f, "Medium"), Select()))->SetPadding(FMargin(0.f, 0.f, 0.f, 18.f));

	struct FStat { FText Label; int32 FFPGAircraftRow::* Field; };
	const FStat Stats[] = {
		{ LOCTEXT("S_Speed", "속도"),   &FFPGAircraftRow::Speed },
		{ LOCTEXT("S_Accel", "가속"),   &FFPGAircraftRow::Accel },
		{ LOCTEXT("S_Turn", "선회"),    &FFPGAircraftRow::Turn },
		{ LOCTEXT("S_Dur", "내구"),     &FFPGAircraftRow::Durability },
		{ LOCTEXT("S_Boost", "부스트"), &FFPGAircraftRow::BoostPower },
	};
	for (const FStat& S : Stats)
	{
		const auto Field = S.Field;
		UHorizontalBox* R = T->ConstructWidget<UHorizontalBox>();
		R->AddChildToHorizontalBox(Sized(T, MakeText(T, S.Label, Font(22.f, "Medium"), InkSub()), 110.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		UHorizontalBoxSlot* BS = R->AddChildToHorizontalBox(Sized(T, MakeDynBar([this, Field]()
		{
			const FFPGAircraftRow* Row = Registry() ? Registry()->FindAircraft(InspectAircraft) : nullptr;
			return Row ? FMath::Clamp((Row->*Field) / StatBarScale, 0.f, 1.f) : 0.f;
		}, HpHealthy(), 12.f), 0.f, 12.f));
		BS->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		BS->SetVerticalAlignment(VAlign_Center);
		UTextBlock* Num = MakeDynText([this, Field]()
		{
			const FFPGAircraftRow* Row = Registry() ? Registry()->FindAircraft(InspectAircraft) : nullptr;
			return Row ? FText::AsNumber(Row->*Field) : FText::GetEmpty();
		}, Numeric(26.f), Ink());
		Num->SetJustification(ETextJustify::Right);
		R->AddChildToHorizontalBox(Sized(T, Num, 64.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		D->AddChildToVerticalBox(R)->SetPadding(FMargin(0.f, 0.f, 0.f, 10.f));
	}
	D->AddChildToVerticalBox(MakeDynText([this]()
	{
		const FFPGAircraftRow* Row = Registry() ? Registry()->FindAircraft(InspectAircraft) : nullptr;
		const int32 Sum = Row ? Row->Speed + Row->Accel + Row->Turn + Row->Durability + Row->BoostPower : 0;
		return FText::Format(LOCTEXT("StatSum", "스탯 합계 {0} — 모든 기체가 같습니다"), FText::AsNumber(Sum));
	}, Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 4.f, 0.f, 4.f));
	D->AddChildToVerticalBox(MakeDynText([this]()
	{
		const FFPGAircraftRow* Row = Registry() ? Registry()->FindAircraft(InspectAircraft) : nullptr;
		return Row ? FText::Format(LOCTEXT("PerkLine", "고유 성능: {0}"), PerkText(Row->Perks)) : FText::GetEmpty();
	}, Font(20.f, "Medium"), Ink()));

	// 기체 도장 (D-37) — 모든 기체 공통 한 가지. 외형 전용 (P8). 팀전에서는 꼬리·날개 끝만 팀 색이 됩니다.
	if (Reg && Reg->GetPaintIds().Num() > 0)
	{
		D->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("PaintTitle", "도장 (모든 기체 공통)")))->SetPadding(FMargin(0.f, 14.f, 0.f, 0.f));
		UUniformGridPanel* PG = T->ConstructWidget<UUniformGridPanel>();
		PG->SetSlotPadding(FMargin(0.f, 0.f, 6.f, 6.f));
		const TArray<FName> PaintIds = Reg->GetPaintIds();
		for (int32 i = 0; i < PaintIds.Num(); ++i)
		{
			const FName Id = PaintIds[i];
			const FFPGPaintRow* Row = Reg->FindPaint(Id);
			FLinearColor Sw;
			const bool bColor = Reg->GetPaintColor(Id, Sw);
			UHorizontalBox* C = T->ConstructWidget<UHorizontalBox>();
			// 기본 도장 견본은 회색 (기체마다 다른 고유 도장)
			C->AddChildToHorizontalBox(Sized(T, MakePlate(T, T->ConstructWidget<USpacer>(), FMargin(0.f), bColor ? Sw : Hex(TEXT("9AA3AB")), 4.f,
				Hex(TEXT("FFFFFF"), 0.35f), 1.f), 20.f, 20.f))->SetVerticalAlignment(VAlign_Center);
			C->AddChildToHorizontalBox(MakeText(T, FText::FromString(Row ? Row->DisplayName : Id.ToString()), Font(18.f, "Medium"), Ink()))
				->SetPadding(FMargin(8.f, 0.f, 0.f, 0.f));
			UFPGMenuButton* B = MakeButton(C, [this, Id]()
			{
				if (UFPGProfileSubsystem* P = Profiles()) { P->SetPaint(Id); Commit(); }
			}, [this, Id]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->GetPaint() == Id; },
				[this, Id]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->IsPaintUnlocked(Id); },
				EButtonKind::Normal, FMargin(10.f, 7.f));
			PG->AddChildToUniformGrid(B, i / 3, i % 3)->SetHorizontalAlignment(HAlign_Fill);
		}
		D->AddChildToVerticalBox(PG)->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	}

	D->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	D->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		const int32 Need = P ? P->GetUnlockLevel(InspectAircraft) : 0;
		if (Need <= 0) { return LOCTEXT("UnlockNoteBase", "기본 제공 기체입니다."); }
		if (P->IsAircraftUnlocked(InspectAircraft)) { return FText::Format(LOCTEXT("UnlockNoteDone", "레벨 {0} 에 해금한 기체입니다."), FText::AsNumber(Need)); }
		return FText::Format(LOCTEXT("UnlockNoteLocked", "레벨 {0} 에 해금됩니다 (지금 Lv.{1}). 경기 중 비행기 마켓에서는 레벨과 상관없이 탈 수 있습니다."),
			FText::AsNumber(Need), FText::AsNumber(P->GetLevel()));
	}, Font(20.f), InkSub()))->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));

	UTextBlock* BoardT = MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		if (P && P->GetProfile()->AircraftId == InspectAircraft) { return LOCTEXT("Boarding", "탑승 중"); }
		if (P && !P->IsAircraftUnlocked(InspectAircraft)) { return LOCTEXT("BoardLocked", "잠김"); }
		return LOCTEXT("Board", "이 기체로 탑승");
	}, Font(26.f, "Bold"), TextOnPrimary());
	BoardT->SetShadowColorAndOpacity(FLinearColor::Transparent);
	BoardT->SetJustification(ETextJustify::Center);
	D->AddChildToVerticalBox(MakeButton(BoardT, [this]()
	{
		if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->AircraftId = InspectAircraft; Commit(); }
	}, nullptr, [this]() { const UFPGProfileSubsystem* P = Profiles(); return P && P->GetProfile()->AircraftId != InspectAircraft && P->IsAircraftUnlocked(InspectAircraft); },
		EButtonKind::Primary, FMargin(40.f, 12.f)))->SetHorizontalAlignment(HAlign_Left);

	H->AddChildToHorizontalBox(MakePlate(T, D, FMargin(28.f, 22.f), Hex(TEXT("0A1A2E"), 0.40f), 14.f, Hex(TEXT("FFFFFF"), 0.08f)))
		->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return H;
}

UWidget* UFPGMenuWidget::BuildLoadoutTab()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeDynText([this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		return FText::Format(LOCTEXT("LoadoutFor", "{0} 부품 구성"), AircraftName(P ? P->GetProfile()->AircraftId : NAME_None));
	}, Font(30.f, "Bold"), Ink()))->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));

	for (int32 SlotIdx = 0; SlotIdx < UFPGProfileSubsystem::ModuleSlotCount; ++SlotIdx)
	{
		auto Current = [this, SlotIdx]() -> FName
		{
			const UFPGProfileSubsystem* P = Profiles();
			return P ? P->GetLoadout(P->GetProfile()->AircraftId).Modules[SlotIdx] : NAME_None;
		};
		V->AddChildToVerticalBox(MakeStepperRow(
			FText::Format(LOCTEXT("ModSlot", "부품 슬롯 {0}"), FText::AsNumber(SlotIdx + 1)),
			[Current]() { return ModuleName(Current()); },
			[this, SlotIdx, Current](int32 Dir)
			{
				UFPGProfileSubsystem* P = Profiles();
				if (!P) { return; }
				// 순환 목록 = [비어 있음, 부품...]
				TArray<FName> Options = { NAME_None };
				// 레벨로 해금된 부품만 (docs/07 §7.3 — 레벨 3부터 순차 해금. Sky Coin 구매는 M2 상점)
				for (const FName Id : ModuleIds) { if (P->IsModuleUnlocked(Id)) { Options.Add(Id); } }
				const int32 Cur = FMath::Max(0, Options.IndexOfByKey(Current()));
				P->SetLoadoutModule(P->GetProfile()->AircraftId, SlotIdx, Options[WrapIndex(Cur + Dir, Options.Num())]);
			}, nullptr,
			[this, Current]()
			{
				const FFPGModuleRow* Row = Registry() ? Registry()->FindModule(Current()) : nullptr;
				return Row ? ModuleEffect(Row) : LOCTEXT("ModEmptyNote", "부품 없음");
			}));
	}

	V->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("ModAll", "부품 목록")))->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
	const UFPGDataRegistry* Reg = Registry();
	for (const FName Id : ModuleIds)
	{
		const FFPGModuleRow* Row = Reg ? Reg->FindModule(Id) : nullptr;
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		H->AddChildToHorizontalBox(Sized(T, MakeText(T, ModuleName(Id), Font(22.f, "Bold"), Ink()), 260.f, 0.f));
		H->AddChildToHorizontalBox(MakeText(T, ModuleEffect(Row), Font(20.f), InkSub()))->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		H->AddChildToHorizontalBox(MakeText(T, Row ? FText::Format(LOCTEXT("ModUnlock", "레벨 {0}"), FText::AsNumber(Row->UnlockLevel)) : FText::GetEmpty(),
			Font(20.f, "Medium"), Record()));
		V->AddChildToVerticalBox(H)->SetPadding(FMargin(4.f, 4.f, 4.f, 6.f));
	}
	V->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* Note = MakeText(T, LOCTEXT("ModNote",
		"부품은 기체마다 따로 저장됩니다. 비행 성능 반영과 레벨 해금·Sky Coin 구매는 진행도 시스템(M2)과 함께 연결됩니다."), Font(20.f), InkSub());
	Note->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Note);
	return V;
}

// ── 부대 탭 (D-35) ────────────────────────────────────────
// 왼쪽: 엠블럼 · 소속 부대 · 부대원 · 탈퇴 / 오른쪽: 엠블럼 조합 · 결성 · 시안 부대 가입
// 🔴 P3 — 버튼 비활성은 편의. 실제 거부는 UFPGSquadronSubsystem::Request* 가 합니다 (거부 사유를 그대로 보여 줌).
// 🔴 P8 — 부대는 외형(엠블럼·태그)만. 이 탭에 능력치를 보여 주지 마십시오.

UFPGSquadronSubsystem* UFPGMenuWidget::Squadrons() const
{
	return UFPGSquadronSubsystem::Get(this);
}

UEditableTextBox* UFPGMenuWidget::MakeInputBox(const FText& Hint, float FontPx)
{
	UEditableTextBox* Box = WidgetTree->ConstructWidget<UEditableTextBox>();
	FEditableTextBoxStyle St = FCoreStyle::Get().GetWidgetStyle<FEditableTextBoxStyle>("NormalEditableTextBox");
	St.SetBackgroundImageNormal(RoundedBrush(Hex(TEXT("0A1A2E"), 0.70f), 10.f, Hex(TEXT("FFFFFF"), 0.22f), 1.f));
	St.SetBackgroundImageHovered(RoundedBrush(Hex(TEXT("0A1A2E"), 0.80f), 10.f, Hex(TEXT("FFFFFF"), 0.42f), 1.f));
	St.SetBackgroundImageFocused(RoundedBrush(Hex(TEXT("0A1A2E"), 0.85f), 10.f, Select(), 2.f));
	St.SetBackgroundImageReadOnly(RoundedBrush(Hex(TEXT("0A1A2E"), 0.40f), 10.f));
	St.SetFont(Font(FontPx, "Bold"));
	St.SetForegroundColor(FSlateColor(Ink()));
	St.SetFocusedForegroundColor(FSlateColor(Ink()));
	St.SetBackgroundColor(FSlateColor(FLinearColor::White));
	St.SetPadding(FMargin(18.f, 12.f));
	Box->SetWidgetStyle(St);
	Box->SetHintText(Hint);
	return Box;
}

UWidget* UFPGMenuWidget::ShowIf(UWidget* W, TFunction<bool()> Visible)
{
	DynVis.Add({ W, MoveTemp(Visible) });
	return W;
}

UImage* UFPGMenuWidget::MakeEmblemImage(TFunction<FFPGEmblem()> Get, float SizePx)
{
	UImage* Img = WidgetTree->ConstructWidget<UImage>();
	DynEmblems.Add({ Img, MoveTemp(Get), FString(), SizePx });
	return Img;
}

UWidget* UFPGMenuWidget::BuildSquadronTab()
{
	UWidgetTree* T = WidgetTree;
	const UFPGDataRegistry* Reg = Registry();

	// 처음 엠블럼 초안 — 소속 부대의 엠블럼, 없으면 첫 시안 부대(매 부대)
	if (const UFPGSquadronSubsystem* Sq = Squadrons(); Sq && Sq->GetLocalSquadron())
	{
		DraftEmblem = Sq->GetLocalSquadron()->GetEmblem();
	}
	else if (Reg && Reg->GetSquadronPresetIds().Num() > 0)
	{
		DraftEmblem = FPGEmblem::FromPreset(Reg->GetSquadronPresetIds()[0], Reg);
	}

	auto Mine = [this]() -> const FFPGSquadronRecord* { const UFPGSquadronSubsystem* Sq = Squadrons(); return Sq ? Sq->GetLocalSquadron() : nullptr; };
	auto CanEdit = [this, Mine]()
	{
		const FFPGSquadronRecord* R = Mine();
		return !R || (R->PresetId.IsNone() && R->LeaderId() == UFPGSquadronSubsystem::LocalPlayerId);
	};
	auto Nickname = [this]()
	{
		const UFPGProfileSubsystem* P = Profiles();
		const FString N = P ? P->GetProfile()->PilotName : FString();
		return N.IsEmpty() ? FString(TEXT("PILOT")) : N;
	};
	auto Say = [this](EFPGSquadronReject R, const FText& Ok)
	{
		SquadronMsg = R == EFPGSquadronReject::None ? Ok : UFPGSquadronSubsystem::RejectText(R);
		bConfirmLeave = false;
	};

	auto TextBtn = [this, T](const FText& Label, TFunction<void()> OnClick, EButtonKind Kind, float Px)
	{
		UTextBlock* Lb = MakeText(T, Label, Font(Px, "Bold"), Kind == EButtonKind::Primary ? TextOnPrimary() : Ink());
		Lb->SetJustification(ETextJustify::Center);
		if (Kind == EButtonKind::Primary) { Lb->SetShadowColorAndOpacity(FLinearColor::Transparent); }
		return MakeButton(Lb, MoveTemp(OnClick), nullptr, nullptr, Kind);
	};

	UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();

	// ── 왼쪽: 엠블럼 · 소속 ──
	UVerticalBox* L = T->ConstructWidget<UVerticalBox>();
	{
		UImage* Big = MakeEmblemImage([this, Mine, CanEdit]()
		{
			const FFPGSquadronRecord* R = Mine();
			return (R && !CanEdit()) ? R->GetEmblem() : DraftEmblem;
		}, 256.f);
		L->AddChildToVerticalBox(Sized(T, Big, 256.f, 256.f))->SetHorizontalAlignment(HAlign_Center);

		UTextBlock* Title = MakeDynText([Mine]()
		{
			const FFPGSquadronRecord* R = Mine();
			return R ? FText::FromString(FString::Printf(TEXT("[%s]  %s"), *R->Tag, *R->Name)) : LOCTEXT("SqNone", "소속 부대 없음");
		}, Font(30.f, "Bold"), Ink());
		Title->SetJustification(ETextJustify::Center);
		L->AddChildToVerticalBox(Title)->SetPadding(FMargin(0.f, 16.f, 0.f, 4.f));

		UTextBlock* Sub = MakeDynText([Mine]()
		{
			const FFPGSquadronRecord* R = Mine();
			if (!R) { return LOCTEXT("SqNoneSub", "부대를 결성하거나 시안 부대에 가입하세요.\n같은 부대원은 기체 꼬리날개에 같은 엠블럼을 답니다."); }
			const FString Leader = R->Members.Num() > 0 ? R->Members[0].Nickname : FString();
			return FText::Format(LOCTEXT("SqSub", "부대원 {0}/{1}명  ·  부대장 {2}{3}"), FText::AsNumber(R->Members.Num()),
				FText::AsNumber(UFPGSquadronSubsystem::MaxMembers), FText::FromString(Leader),
				R->LeaderId() == UFPGSquadronSubsystem::LocalPlayerId ? LOCTEXT("SqMeLeader", " (나)") : FText::GetEmpty());
		}, Font(20.f), InkSub());
		Sub->SetJustification(ETextJustify::Center);
		Sub->SetAutoWrapText(true);
		L->AddChildToVerticalBox(Sub)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));

		// 부대원 목록 (앞 10명)
		UTextBlock* Roster = MakeDynText([Mine]()
		{
			const FFPGSquadronRecord* R = Mine();
			if (!R) { return FText::GetEmpty(); }
			FString Out;
			for (int32 i = 0; i < FMath::Min(R->Members.Num(), 10); ++i)
			{
				const FFPGSquadronMember& M = R->Members[i];
				Out += FString::Printf(TEXT("%s%s%s\n"), i == 0 ? TEXT("♛ ") : TEXT("· "), *M.Nickname,
					M.Id == UFPGSquadronSubsystem::LocalPlayerId ? TEXT("  (나)") : TEXT(""));
			}
			if (R->Members.Num() > 10) { Out += FString::Printf(TEXT("… 외 %d명"), R->Members.Num() - 10); }
			return FText::FromString(Out.TrimEnd());
		}, Font(20.f, "Medium"), Ink());
		L->AddChildToVerticalBox(ShowIf(MakePlate(T, Roster, FMargin(20.f, 12.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f)),
			[Mine]() { return Mine() != nullptr; }))->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));

		UTextBlock* Msg = MakeDynText([this]() { return SquadronMsg; }, Font(20.f, "Bold"), Hex(TEXT("FFB347")));
		Msg->SetAutoWrapText(true);
		Msg->SetJustification(ETextJustify::Center);
		L->AddChildToVerticalBox(Msg)->SetPadding(FMargin(0.f, 0.f, 0.f, 12.f));

		UTextBlock* LeaveLabel = MakeDynText([this]()
		{
			return bConfirmLeave ? LOCTEXT("SqLeaveConfirm", "한 번 더 누르면 탈퇴") : LOCTEXT("SqLeave", "부대 탈퇴");
		}, Font(22.f, "Bold"), Ink());
		LeaveLabel->SetJustification(ETextJustify::Center);
		UFPGMenuButton* Leave = MakeButton(LeaveLabel, [this, Say]()
		{
			UFPGSquadronSubsystem* Sq = Squadrons();
			if (!Sq) { return; }
			if (!bConfirmLeave)
			{
				// 혼자 남은 부대장이 나가면 부대가 해산됩니다 — 되돌릴 수 없으니 한 번 더 묻습니다.
				const FFPGSquadronRecord* R = Sq->GetLocalSquadron();
				SquadronMsg = (R && R->PresetId.IsNone() && R->Members.Num() <= 1)
					? LOCTEXT("SqDisbandWarn", "혼자 남은 부대입니다. 탈퇴하면 부대가 해산됩니다.")
					: LOCTEXT("SqLeaveWarn", "탈퇴하면 기체의 부대 엠블럼이 사라집니다.");
				bConfirmLeave = true;
				return;
			}
			Say(Sq->RequestLeave(UFPGSquadronSubsystem::LocalPlayerId), LOCTEXT("SqLeft", "부대에서 탈퇴했습니다."));
		});
		L->AddChildToVerticalBox(ShowIf(Leave, [Mine]() { return Mine() != nullptr; }));
	}
	H->AddChildToHorizontalBox(Sized(T, L, 420.f, 0.f))->SetPadding(FMargin(0.f, 0.f, 36.f, 0.f));

	// ── 오른쪽: 엠블럼 조합 · 결성 · 가입 ──
	UVerticalBox* R = T->ConstructWidget<UVerticalBox>();
	{
		UVerticalBox* Editor = T->ConstructWidget<UVerticalBox>();
		Editor->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("SqEmblem", "엠블럼 조합")));
		auto PartRow = [&](const FText& Label, FName Kind, FName FFPGEmblem::* Field)
		{
			const TArray<FName> Ids = Reg ? Reg->GetEmblemPartIds(Kind) : TArray<FName>();
			Editor->AddChildToVerticalBox(MakeStepperRow(Label,
				[this, Field]()
				{
					const FFPGEmblemPartRow* Row = Registry() ? Registry()->FindEmblemPart(DraftEmblem.*Field) : nullptr;
					return Row ? FText::FromString(Row->DisplayName) : FText::FromName(DraftEmblem.*Field);
				},
				[this, Field, Ids](int32 Dir)
				{
					if (Ids.Num() == 0) { return; }
					const int32 Cur = FMath::Max(0, Ids.IndexOfByKey(DraftEmblem.*Field));
					DraftEmblem.*Field = Ids[WrapIndex(Cur + Dir, Ids.Num())];
					SquadronMsg = FText::GetEmpty();
				}));
		};
		PartRow(LOCTEXT("SqFrame", "틀"), TEXT("Frame"), &FFPGEmblem::Frame);
		PartRow(LOCTEXT("SqSymbol", "문양"), TEXT("Symbol"), &FFPGEmblem::Symbol);
		PartRow(LOCTEXT("SqField", "바탕색"), TEXT("Color"), &FFPGEmblem::FieldColor);
		PartRow(LOCTEXT("SqInk", "문양색"), TEXT("Color"), &FFPGEmblem::SymbolColor);
		PartRow(LOCTEXT("SqRim", "테두리색"), TEXT("Color"), &FFPGEmblem::RimColor);

		// 부대장 — 엠블럼 저장 (부대원 모두의 기체에 반영)
		UFPGMenuButton* SaveEmblem = TextBtn(LOCTEXT("SqSaveEmblem", "엠블럼 저장 · 부대원 전체에 적용"), [this, Say]()
		{
			if (UFPGSquadronSubsystem* Sq = Squadrons())
			{
				Say(Sq->RequestSetEmblem(UFPGSquadronSubsystem::LocalPlayerId, DraftEmblem), LOCTEXT("SqEmblemSaved", "엠블럼을 바꿨습니다."));
			}
		}, EButtonKind::Primary, 22.f);
		SaveEmblem->SetClickSound(EFPGSfx::UI_Save);
		Editor->AddChildToVerticalBox(ShowIf(SaveEmblem, [Mine]() { return Mine() != nullptr; }))->SetPadding(FMargin(0.f, 8.f, 0.f, 0.f));
		R->AddChildToVerticalBox(ShowIf(Editor, CanEdit));

		// 결성 — 이름 · 태그
		UVerticalBox* Create = T->ConstructWidget<UVerticalBox>();
		Create->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("SqCreate", "부대 결성")))->SetPadding(FMargin(0.f, 16.f, 0.f, 0.f));
		UHorizontalBox* Inputs = T->ConstructWidget<UHorizontalBox>();
		SquadronNameBox = MakeInputBox(FText::Format(LOCTEXT("SqNameHint", "부대 이름 ({0}~{1}자)"),
			FText::AsNumber(UFPGSquadronSubsystem::NameMinLen), FText::AsNumber(UFPGSquadronSubsystem::NameMaxLen)), 24.f);
		SquadronTagBox = MakeInputBox(LOCTEXT("SqTagHint", "태그 (영문 2~5)"), 24.f);
		Inputs->AddChildToHorizontalBox(SquadronNameBox)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		Inputs->AddChildToHorizontalBox(Sized(T, SquadronTagBox, 220.f, 0.f))->SetPadding(FMargin(10.f, 0.f, 10.f, 0.f));
		Inputs->AddChildToHorizontalBox(TextBtn(LOCTEXT("SqCreateBtn", "결성"), [this, Say, Nickname]()
		{
			UFPGSquadronSubsystem* Sq = Squadrons();
			if (!Sq || !SquadronNameBox || !SquadronTagBox) { return; }
			Say(Sq->RequestCreate(UFPGSquadronSubsystem::LocalPlayerId, Nickname(), SquadronNameBox->GetText().ToString(),
				SquadronTagBox->GetText().ToString(), DraftEmblem), LOCTEXT("SqCreated", "부대를 결성했습니다. 이제 출격하면 꼬리날개에 엠블럼이 붙습니다."));
		}, EButtonKind::Primary, 24.f));
		Create->AddChildToVerticalBox(Inputs);
		R->AddChildToVerticalBox(ShowIf(Create, [Mine]() { return Mine() == nullptr; }));

		// 시안 부대 — 가입
		UVerticalBox* Presets = T->ConstructWidget<UVerticalBox>();
		Presets->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("SqPresets", "시안 부대 (가입해 보기)")))->SetPadding(FMargin(0.f, 20.f, 0.f, 0.f));
		for (const FName PresetId : Reg ? Reg->GetSquadronPresetIds() : TArray<FName>())
		{
			const FFPGSquadronPresetRow* Row = Reg->FindSquadronPreset(PresetId);
			if (!Row) { continue; }
			UHorizontalBox* PH = T->ConstructWidget<UHorizontalBox>();
			const FFPGEmblem PE = FPGEmblem::FromPreset(PresetId, Reg);
			PH->AddChildToHorizontalBox(Sized(T, MakeEmblemImage([PE]() { return PE; }, 64.f), 64.f, 64.f))->SetVerticalAlignment(VAlign_Center);
			UVerticalBox* Info = T->ConstructWidget<UVerticalBox>();
			Info->AddChildToVerticalBox(MakeText(T, FText::FromString(FString::Printf(TEXT("[%s]  %s"), *Row->Tag, *Row->Name)), Font(24.f, "Bold"), Ink()));
			const FString Id = PresetId.ToString();
			Info->AddChildToVerticalBox(MakeDynText([this, Id]()
			{
				const UFPGSquadronSubsystem* Sq = Squadrons();
				const FFPGSquadronRecord* Rec = Sq ? Sq->Find(Id) : nullptr;
				return Rec ? FText::Format(LOCTEXT("SqPresetSub", "부대원 {0}명 · 부대장 {1}"), FText::AsNumber(Rec->Members.Num()),
					FText::FromString(Rec->Members.Num() > 0 ? Rec->Members[0].Nickname : FString())) : FText::GetEmpty();
			}, Font(20.f), InkSub()));
			UHorizontalBoxSlot* InfoSlot = PH->AddChildToHorizontalBox(Info);
			InfoSlot->SetPadding(FMargin(16.f, 0.f));
			InfoSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
			InfoSlot->SetVerticalAlignment(VAlign_Center);
			PH->AddChildToHorizontalBox(TextBtn(LOCTEXT("SqJoin", "가입"), [this, Say, Nickname, Id]()
			{
				if (UFPGSquadronSubsystem* Sq = Squadrons())
				{
					Say(Sq->RequestJoin(UFPGSquadronSubsystem::LocalPlayerId, Nickname(), Id), LOCTEXT("SqJoined", "부대에 가입했습니다."));
				}
			}, EButtonKind::Normal, 22.f))->SetVerticalAlignment(VAlign_Center);
			Presets->AddChildToVerticalBox(MakePlate(T, PH, FMargin(16.f, 10.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f)))
				->SetPadding(FMargin(0.f, 0.f, 0.f, 8.f));
		}
		R->AddChildToVerticalBox(ShowIf(Presets, [Mine]() { return Mine() == nullptr; }));

		R->AddChildToVerticalBox(T->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		UTextBlock* Note = MakeText(T, LOCTEXT("SqNote",
			"팀전에서는 기체 강조색(꼬리 끝·날개 끝)이 팀 색으로 바뀌고, 부대 엠블럼은 꼬리날개에 그대로 남습니다. "
			"부대는 외형만 바꿉니다. 온라인 부대 목록·초대는 멀티플레이(M3)와 함께 열립니다."), Font(20.f), InkSub());
		Note->SetAutoWrapText(true);
		R->AddChildToVerticalBox(Note);
	}
	H->AddChildToHorizontalBox(R)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return H;
}

// ── 환경 설정 ─────────────────────────────────────────────

UWidget* UFPGMenuWidget::BuildEnvPage()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeHeader(LOCTEXT("EnvTitle", "환경 설정"), LOCTEXT("EnvSub", "바꾸는 즉시 적용되고 저장됩니다.")));
	V->AddChildToVerticalBox(MakeTabs({ LOCTEXT("Tab_Gfx", "그래픽"), LOCTEXT("Tab_Sound", "사운드"), LOCTEXT("Tab_Controls", "조작") }, &EnvTab));
	EnvSwitcher = T->ConstructWidget<UWidgetSwitcher>();
	EnvSwitcher->AddChild(BuildGraphicsTab());
	EnvSwitcher->AddChild(BuildSoundTab());
	EnvSwitcher->AddChild(BuildControlsTab());
	V->AddChildToVerticalBox(EnvSwitcher)->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	return V;
}

UWidget* UFPGMenuWidget::BuildGraphicsTab()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();

	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("G_Window", "화면 모드"),
		[]()
		{
			const UGameUserSettings* G = GUS();
			switch (G ? G->GetFullscreenMode() : EWindowMode::Windowed)
			{
			case EWindowMode::Fullscreen:         return LOCTEXT("Win_Full", "전체 화면");
			case EWindowMode::WindowedFullscreen: return LOCTEXT("Win_Borderless", "테두리 없는 창");
			default:                              return LOCTEXT("Win_Windowed", "창 모드");
			}
		},
		[](int32 Dir)
		{
			UGameUserSettings* G = GUS();
			if (!G) { return; }
			const int32 Cur = static_cast<int32>(G->GetFullscreenMode());
			G->SetFullscreenMode(static_cast<EWindowMode::Type>(WrapIndex(Cur + Dir, 3)));
			G->ApplyResolutionSettings(false);
			G->SaveSettings();
		}));

	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("G_Res", "해상도"),
		[]()
		{
			const UGameUserSettings* G = GUS();
			const FIntPoint R = G ? G->GetScreenResolution() : FIntPoint::ZeroValue;
			return FText::FromString(FString::Printf(TEXT("%d × %d"), R.X, R.Y));
		},
		[this](int32 Dir)
		{
			UGameUserSettings* G = GUS();
			if (!G || Resolutions.Num() == 0) { return; }
			const FIntPoint Cur = G->GetScreenResolution();
			int32 Idx = Resolutions.IndexOfByKey(Cur);
			if (Idx == INDEX_NONE)
			{
				// 목록에 없는 창 크기 — 가장 가까운 것부터
				Idx = 0;
				for (int32 i = 0; i < Resolutions.Num(); ++i) { if (Resolutions[i].X * Resolutions[i].Y <= Cur.X * Cur.Y) { Idx = i; } }
			}
			else { Idx = FMath::Clamp(Idx + Dir, 0, Resolutions.Num() - 1); }
			G->SetScreenResolution(Resolutions[Idx]);
			G->ApplyResolutionSettings(false);
			G->SaveSettings();
		}));

	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("G_Quality", "전체 품질"),
		[]()
		{
			const UGameUserSettings* G = GUS();
			switch (G ? G->GetOverallScalabilityLevel() : -1)
			{
			case 0:  return LOCTEXT("Q0", "낮음");
			case 1:  return LOCTEXT("Q1", "중간");
			case 2:  return LOCTEXT("Q2", "높음");
			case 3:  return LOCTEXT("Q3", "최고");
			case 4:  return LOCTEXT("Q4", "시네마틱");
			default: return LOCTEXT("QCustom", "사용자 지정");
			}
		},
		[](int32 Dir)
		{
			UGameUserSettings* G = GUS();
			if (!G) { return; }
			const int32 Cur = G->GetOverallScalabilityLevel();
			G->SetOverallScalabilityLevel(FMath::Clamp((Cur < 0 ? 2 : Cur) + Dir, 0, 3));
			G->ApplyNonResolutionSettings();
			G->SaveSettings();
		}, nullptr, []() { return LOCTEXT("QualityNote", "60fps 가 우선입니다 — 프레임이 떨어지면 한 단계 낮추십시오 (docs/10)."); }));

	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("G_VSync", "수직 동기화"),
		[]() { const UGameUserSettings* G = GUS(); return OnOff(G && G->IsVSyncEnabled()); },
		[](int32)
		{
			UGameUserSettings* G = GUS();
			if (!G) { return; }
			G->SetVSyncEnabled(!G->IsVSyncEnabled());
			G->ApplyNonResolutionSettings();
			G->SaveSettings();
		}));

	static const float Limits[] = { 30.f, 60.f, 90.f, 120.f, 144.f, 0.f };
	static constexpr int32 NumLimits = static_cast<int32>(UE_ARRAY_COUNT(Limits));
	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("G_Fps", "프레임 제한"),
		[]()
		{
			const UGameUserSettings* G = GUS();
			const float L = G ? G->GetFrameRateLimit() : 0.f;
			return L <= 0.f ? LOCTEXT("FpsUnlimited", "제한 없음") : FText::Format(LOCTEXT("FpsFmt", "{0} fps"), FText::AsNumber(FMath::RoundToInt(L)));
		},
		[](int32 Dir)
		{
			UGameUserSettings* G = GUS();
			if (!G) { return; }
			int32 Idx = NumLimits - 1;
			for (int32 i = 0; i < NumLimits; ++i) { if (FMath::IsNearlyEqual(Limits[i], G->GetFrameRateLimit())) { Idx = i; } }
			G->SetFrameRateLimit(Limits[WrapIndex(Idx + Dir, NumLimits)]);
			G->ApplyNonResolutionSettings();
			G->SaveSettings();
		}));

	// D-22 영화 톤 — 끄기 옵션
	auto Effect = [this](const FText& Label, bool FFPGUserSettings::* Field)
	{
		return MakeStepperRow(Label,
			[this, Field]() { const UFPGProfileSubsystem* P = Profiles(); return OnOff(P && P->GetProfile()->Settings.*Field); },
			[this, Field](int32) { if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->Settings.*Field = !(P->GetProfile()->Settings.*Field); } });
	};
	V->AddChildToVerticalBox(Effect(LOCTEXT("G_Blur", "모션 블러"), &FFPGUserSettings::bMotionBlur));
	V->AddChildToVerticalBox(Effect(LOCTEXT("G_Fringe", "색수차"), &FFPGUserSettings::bChromaticAberration));
	V->AddChildToVerticalBox(Effect(LOCTEXT("G_Grain", "필름 그레인"), &FFPGUserSettings::bFilmGrain));
	return V;
}

UWidget* UFPGMenuWidget::BuildSoundTab()
{
	UVerticalBox* V = WidgetTree->ConstructWidget<UVerticalBox>();
	auto Volume = [this](const FText& Label, float FFPGUserSettings::* Field, bool bWired)
	{
		return MakeStepperRow(Label,
			[this, Field]() { const UFPGProfileSubsystem* P = Profiles(); return Percent(P ? P->GetProfile()->Settings.*Field : 0.f); },
			[this, Field](int32 Dir)
			{
				if (UFPGProfileSubsystem* P = Profiles())
				{
					float& Vol = P->GetProfile()->Settings.*Field;
					Vol = FMath::Clamp(FMath::RoundToFloat((Vol + Dir * 0.1f) * 10.f) / 10.f, 0.f, 1.f);
				}
			},
			[this, Field]() { const UFPGProfileSubsystem* P = Profiles(); return P ? P->GetProfile()->Settings.*Field : 0.f; },
			bWired ? TFunction<FText()>() : TFunction<FText()>([]() { return LOCTEXT("VolNote", "음악 볼륨은 배경 음악이 들어오는 M2 에 연결됩니다."); }));
	};
	V->AddChildToVerticalBox(Volume(LOCTEXT("V_Master", "마스터 볼륨"), &FFPGUserSettings::MasterVolume, true));
	V->AddChildToVerticalBox(Volume(LOCTEXT("V_Music", "음악"), &FFPGUserSettings::MusicVolume, false));
	V->AddChildToVerticalBox(Volume(LOCTEXT("V_Sfx", "효과음"), &FFPGUserSettings::SfxVolume, true));

	V->AddChildToVerticalBox(WidgetTree->ConstructWidget<USpacer>())->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
	UTextBlock* ResetT = MakeText(WidgetTree, LOCTEXT("ResetFx", "사운드 · 화면 효과 · 조작 기본값으로"), Font(22.f, "Medium"), Ink());
	V->AddChildToVerticalBox(MakeButton(ResetT, [this]()
	{
		if (UFPGProfileSubsystem* P = Profiles()) { P->ResetSettingsToDefault(); Commit(); }
	}))->SetHorizontalAlignment(HAlign_Left);
	return V;
}

UWidget* UFPGMenuWidget::BuildControlsTab()
{
	UWidgetTree* T = WidgetTree;
	UVerticalBox* V = T->ConstructWidget<UVerticalBox>();
	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("C_Minimap", "미니맵 방향"),
		[this]()
		{
			const UFPGProfileSubsystem* P = Profiles();
			return P && P->GetProfile()->Settings.bMinimapNorthUp ? LOCTEXT("NorthUp", "북쪽 고정") : LOCTEXT("HeadingUp", "기수 정렬");
		},
		[this](int32) { if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->Settings.bMinimapNorthUp = !P->GetProfile()->Settings.bMinimapNorthUp; } },
		nullptr, []() { return LOCTEXT("MinimapNote", "docs/05 §5.3 — 경기 중 HUD 미니맵에 적용됩니다."); }));
	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("C_View", "시점"),
		[this]()
		{
			const UFPGProfileSubsystem* P = Profiles();
			return P && P->GetProfile()->Settings.bCockpitView ? LOCTEXT("ViewCockpit", "조종석 (1인칭)") : LOCTEXT("ViewChase", "추적 (3인칭)");
		},
		[this](int32) { if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->Settings.bCockpitView = !P->GetProfile()->Settings.bCockpitView; } },
		nullptr, []() { return LOCTEXT("ViewNote", "D-57 — 출격할 때의 시점. 경기 중에는 V (패드: 왼쪽 스틱 누르기) 로 바로 바꿀 수 있습니다."); }));
	V->AddChildToVerticalBox(MakeStepperRow(LOCTEXT("C_Tutorial", "조작 안내 (튜토리얼)"),
		[this]()
		{
			const UFPGProfileSubsystem* P = Profiles();
			return P && !P->GetProfile()->bTutorialDone ? LOCTEXT("TutNext", "다음 출격에 표시") : LOCTEXT("TutDone", "완료함");
		},
		[this](int32) { if (UFPGProfileSubsystem* P = Profiles()) { P->GetProfile()->bTutorialDone = !P->GetProfile()->bTutorialDone; } },
		nullptr, []() { return LOCTEXT("TutNote", "docs/09 §9.7 — 첫 출격 때 화면 오른쪽에 단계별 안내. 다시 보려면 \"다음 출격에 표시\"."); }));

	V->AddChildToVerticalBox(MakeSectionLabel(LOCTEXT("KeysTitle", "키 배치")))->SetPadding(FMargin(0.f, 12.f, 0.f, 0.f));
	const FFPGKeyBindings Keys;
	struct FKeyRow { FText Label; FKey Key; FKey Pad; };
	const FKeyRow Rows[] = {
		{ LOCTEXT("K_Thrust", "가속"),             Keys.Thrust,    Keys.PadThrust },
		{ LOCTEXT("K_Brake", "감속"),              Keys.Brake,     Keys.PadBrake },
		{ LOCTEXT("K_RollL", "왼쪽 롤"),           Keys.RollLeft,  FKey() },
		{ LOCTEXT("K_RollR", "오른쪽 롤"),         Keys.RollRight, FKey() },
		{ LOCTEXT("K_Vector", "벡터 기동 (홀드)"), Keys.Vector,    Keys.PadVector },
		{ LOCTEXT("K_Boost", "부스트"),            Keys.Boost,     Keys.PadBoost },
		{ LOCTEXT("K_Fire", "무기 · 아이템"),      Keys.Fire,      Keys.PadFire },
		{ LOCTEXT("K_Item", "아이템 변경"),        Keys.CycleItem, FKey() },
		{ LOCTEXT("K_View", "시점 전환"),          Keys.ToggleView, Keys.PadToggleView },
		{ LOCTEXT("K_DroneMode", "드론 명령 (HIVE)"),   Keys.DroneMode, FKey() },
		{ LOCTEXT("K_DroneStrike", "드론 자폭 (HIVE)"), Keys.DroneStrike, FKey() },
		{ LOCTEXT("K_DroneCam", "드론 카메라 (HIVE)"),   Keys.DroneCam, FKey() },
	};
	for (const FKeyRow& R : Rows)
	{
		UHorizontalBox* H = T->ConstructWidget<UHorizontalBox>();
		UHorizontalBoxSlot* LabelSlot = H->AddChildToHorizontalBox(MakeText(T, R.Label, Font(22.f, "Medium"), Ink()));
		LabelSlot->SetSize(FSlateChildSize(ESlateSizeRule::Fill));
		LabelSlot->SetVerticalAlignment(VAlign_Center);
		H->AddChildToHorizontalBox(Sized(T, MakeKeycap(T, R.Key.GetDisplayName(false)), 0.f, 0.f))->SetPadding(FMargin(0.f, 0.f, 16.f, 0.f));
		UTextBlock* Pad = MakeText(T, R.Pad.IsValid() ? R.Pad.GetDisplayName(false) : FText::FromString(TEXT("—")), Font(20.f), InkSub());
		H->AddChildToHorizontalBox(Sized(T, Pad, 280.f, 0.f))->SetVerticalAlignment(VAlign_Center);
		V->AddChildToVerticalBox(MakePlate(T, H, FMargin(20.f, 6.f), Hex(TEXT("0A1A2E"), 0.40f), 10.f, Hex(TEXT("FFFFFF"), 0.08f)))
			->SetPadding(FMargin(0.f, 0.f, 0.f, 6.f));
	}
	UTextBlock* Note = MakeText(T, LOCTEXT("KeysNote", "키 변경(리바인딩)은 M2 에 추가됩니다 (docs/03 §3.5). 게임패드 표시는 오른쪽 열."), Font(20.f), InkSub());
	Note->SetAutoWrapText(true);
	V->AddChildToVerticalBox(Note)->SetPadding(FMargin(0.f, 6.f, 0.f, 0.f));
	return V;
}

// ─────────────────────────────────────────────────────────────
// 상태
// ─────────────────────────────────────────────────────────────

void UFPGMenuWidget::Commit()
{
	if (UFPGProfileSubsystem* P = Profiles())
	{
		P->Save();
		P->ApplyRuntimeSettings();
	}
	Refresh();
}

void UFPGMenuWidget::Refresh()
{
	if (PageSwitcher)  { PageSwitcher->SetActiveWidgetIndex(static_cast<int32>(Page)); }
	if (PilotSwitcher) { PilotSwitcher->SetActiveWidgetIndex(PilotTab); }
	if (EnvSwitcher)   { EnvSwitcher->SetActiveWidgetIndex(EnvTab); }
	if (SoloSwitcher)  { SoloSwitcher->SetActiveWidgetIndex(SoloTab); }
	SyncPilotStudio();

	for (FDynText& D : DynTexts) { if (D.Widget && D.Get) { D.Widget->SetText(D.Get()); } }
	for (FDynBar& B : DynBars)   { if (B.Widget && B.Get) { B.Widget->SetPercent(B.Get()); } }
	for (FDynVis& V : DynVis)
	{
		if (V.Widget && V.Visible) { V.Widget->SetVisibility(V.Visible() ? ESlateVisibility::Visible : ESlateVisibility::Collapsed); }
	}
	for (FDynEmblem& E : DynEmblems)
	{
		if (!E.Widget || !E.Get) { continue; }
		const FFPGEmblem Emblem = E.Get();
		const FString Code = Emblem.ToCode();
		if (Code == E.Last) { continue; }
		E.Last = Code;
		UTexture2D* Tex = FPGEmblem::GetTexture(Emblem, Registry(), FMath::RoundToInt(E.Size));
		E.Widget->SetBrushFromTexture(Tex, /*bMatchSize=*/false);
		E.Widget->SetRenderOpacity(Tex ? 1.f : 0.f);
	}
	for (FSelectable& S : Selectables)
	{
		if (!S.Button) { continue; }
		const bool bSel = S.IsSelected ? S.IsSelected() : false;
		const bool bEn = S.IsEnabled ? S.IsEnabled() : true;
		const int8 State = (bSel ? 1 : 0) | (bEn ? 2 : 0);
		if (State == S.LastState) { continue; }
		S.LastState = State;
		S.Button->SetStyle(MakeButtonStyle(bSel, S.Kind == EButtonKind::Primary ? 1 : 0));
		S.Button->SetIsEnabled(bEn);
		S.Button->SetRenderOpacity(bEn ? 1.f : 0.45f);
	}
}

void UFPGMenuWidget::GoBack()
{
	if (Page != EPage::Play) { Page = EPage::Play; Refresh(); }
}

FReply UFPGMenuWidget::NativeOnKeyDown(const FGeometry& InGeometry, const FKeyEvent& InKeyEvent)
{
	const FKey Key = InKeyEvent.GetKey();
	if (Key == EKeys::Escape || Key == EKeys::Gamepad_FaceButton_Right)
	{
		if (PracticeModal && PracticeModal->IsVisible()) { PracticeModal->SetVisibility(ESlateVisibility::Collapsed); return FReply::Handled(); }
		GoBack();
		return FReply::Handled();
	}
	return Super::NativeOnKeyDown(InGeometry, InKeyEvent);
}

void UFPGMenuWidget::ShowPilotForCapture(FName PilotId, FName HelmetId, FName SuitId, bool bCloseUp, float Yaw, bool bCommit)
{
	if (PracticeModal) { PracticeModal->SetVisibility(ESlateVisibility::Collapsed); }
	Page = EPage::Pilot;
	PilotTab = PilotTabIndex;
	InspectPilot = PilotId;
	const FFPGPilotRow* Row = Registry() ? Registry()->FindPilot(PilotId) : nullptr;
	if (UFPGProfileSubsystem* P = Profiles(); P && Row)
	{
		P->SetPilotGear(PilotId, HelmetId.IsNone() ? Row->DefaultHelmet : HelmetId);
		P->SetPilotGear(PilotId, SuitId.IsNone() ? Row->DefaultSuit : SuitId);
		if (bCommit) { P->GetProfile()->PilotId = PilotId; Commit(); }
	}
	Refresh();
	if (AFPGPilotStudio* S = AFPGPilotStudio::Get(GetWorld()))
	{
		S->SetCloseUp(bCloseUp);
		S->SetYaw(Yaw);
	}
	Refresh();   // 전신/얼굴 버튼 강조
}

void UFPGMenuWidget::ShowPageForCapture(int32 Index)
{
	if (PracticeModal) { PracticeModal->SetVisibility(ESlateVisibility::Collapsed); }
	if (Index <= 0)      { Page = EPage::Play; }
	else if (Index <= 3) { Page = EPage::Pilot; PilotTab = (Index == 1) ? 0 : Index; }   // 1 프로필 · 2 기체 · 3 로드아웃
	else if (Index == 10) { Page = EPage::Pilot; PilotTab = PilotTabIndex; }
	else if (Index == 11) { Page = EPage::Pilot; PilotTab = SquadronTabIndex; }
	else if (Index <= 6) { Page = EPage::Env; EnvTab = FMath::Clamp(Index - 4, 0, 2); }
	else if (Index == 7) { Page = EPage::Lobby; if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this)) { R->LeaveRoom(); } }
	else if (Index == 8) { Page = EPage::Lobby; if (Lobby) { Lobby->CreateRoom(); Lobby->DemoChangeMap(); } }
	else if (Index == 9)
	{
		if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this)) { R->LeaveRoom(); }
		Page = EPage::Play;
		if (PracticeModal) { PracticeModal->SetVisibility(ESlateVisibility::Visible); }
	}
	else if (Index == 14)
	{
		// 앞 장(13)의 출격 준비 화면 덮개를 걷어 냄
		if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this)) { R->LeaveRoom(); }
		// 로비 페이지가 접히면 NativeTick 이 돌지 않아 덮개가 남습니다 — 직접 걷습니다.
		if (Lobby && Lobby->GetTeamSelect() && Lobby->GetTeamSelect()->IsInViewport()) { Lobby->GetTeamSelect()->RemoveFromParent(); }
		Page = EPage::Scenario;
		SoloTab = 0;
		// 소속 부대 (D-44) — 촬영은 세이브를 건드리지 않게 메모리에서만 HAWKS
		if (UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this)) { P->GetProfile()->ScenarioFaction = TEXT("HAWKS"); }
		if (ScenarioPage) { ScenarioPage->SetFactionPickerForCapture(false); }
	}
	else if (Index == 15)
	{
		Page = EPage::Scenario;   // 지원 부대 선택 화면
		SoloTab = 0;
		if (ScenarioPage) { ScenarioPage->SetFactionPickerForCapture(true); }
	}
	else if (Index == 16)
	{
		// EAGLES 를 고른 모습 — 브리핑 문구·라이벌이 HAWKS 로 바뀜 (메모리에서만)
		Page = EPage::Scenario;
		SoloTab = 0;
		if (UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this)) { P->GetProfile()->ScenarioFaction = TEXT("EAGLES"); }
		if (ScenarioPage) { ScenarioPage->SetFactionPickerForCapture(false); ScenarioPage->SelectMission(TEXT("SC_A1_M1")); }
	}
	else if (Index == 17)
	{
		// 출격 화면 팀전 (D-68) — 봇과 3:3, 내 역할 뱅가드 (촬영은 세이브를 건드리지 않게 메모리에서만)
		if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this)) { R->LeaveRoom(); }
		Page = EPage::Play;
		if (UFPGProfileSubsystem* P = UFPGProfileSubsystem::Get(this))
		{
			P->GetProfile()->LastModeId = TEXT("BattleTeam");
			P->GetProfile()->TeamBattleSize = 3;
			P->GetProfile()->TeamBattleRole = TEXT("ROLE_VANGUARD");
		}
	}
	else if (Index == 18 || Index == 19)
	{
		// 개인 모드 → 챌린지 탭 (D-74) — 18 주간 순위표 · 19 전체 기간
		Page = EPage::Scenario;
		SoloTab = 1;
		if (ChallengePage) { ChallengePage->SetPeriodForCapture(Index == 18 ? FPGChallenge::EPeriod::Week : FPGChallenge::EPeriod::AllTime); }
	}
	else if (Index == 12)
	{
		// 팀전 출격 준비 화면 (D-37) — 방을 새로 만들고 5:5 팀전으로 바꾼 뒤 전원 준비 → Selecting
		Page = EPage::Lobby;
		if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this))
		{
			R->LeaveRoom();
			if (Lobby) { Lobby->CreateRoom(); }
			const FString Me = R->GetLocalId();
			R->BotPickDelay = 8.f;   // 촬영용 — 봇이 천천히 확정해야 다음 장에서 역할 바꾸기가 보입니다
			R->RequestChangeMode(Me, FPGTeamBattle::ModeId(), R->GetState().SettingsVersion);
			R->Advance(10.f);   // 봇 준비
			R->RequestSetReady(Me, true, R->GetState().SettingsVersion);
			R->Advance(0.1f);   // 전원 준비 → 출격 준비 화면
			R->Advance(3.f);    // 봇 몇 명은 확정한 모습으로
		}
		if (Lobby) { Lobby->ClearToasts(); }
	}
	else if (Index == 13)
	{
		// 같은 화면에서 역할(암살)·전투기·아이템을 바꾼 모습 (D-40)
		if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this))
		{
			const FString Me = R->GetLocalId();
			// 아직 확정 안 한 우리 팀 봇의 역할을 가져옵니다 (확정한 봇·사람의 역할은 거부되므로)
			if (const FFPGRoomPlayer* MeP = R->FindPlayer(Me))
			{
				for (const FFPGRoomPlayer& X : R->GetState().Players)
				{
					if (X.bBot && !X.bPicked && X.Team == MeP->Team && !X.RoleId.IsNone()) { R->RequestSetRole(Me, X.RoleId); break; }
				}
			}
			R->RequestSetPick(Me, TEXT("PILOT_RAVEN"), NAME_None, {});
			R->RequestSetPick(Me, NAME_None, TEXT("AIRCRAFT_DART"), {});   // 잠겨 있으면 거부되고 그대로
			R->Advance(1.f);
		}
		if (Lobby) { Lobby->ClearToasts(); }
	}
	Refresh();
}

void UFPGMenuWidget::OpenScenario()
{
	Page = EPage::Scenario;
	SoloTab = 0;
	Refresh();
}

void UFPGMenuWidget::OpenChallenge()
{
	Page = EPage::Scenario;
	SoloTab = 1;
	Refresh();
}

void UFPGMenuWidget::OpenLobby()
{
	Page = EPage::Lobby;
	if (UFPGRoomSubsystem* R = UFPGRoomSubsystem::Get(this)) { R->ReturnToRoom(); }
	Refresh();
}

#undef LOCTEXT_NAMESPACE
