#include "Squadron/FPGSquadronSubsystem.h"

#include "Core/Services/FPGDataRegistry.h"
#include "Engine/GameInstance.h"
#include "Engine/World.h"
#include "Kismet/GameplayStatics.h"

#define LOCTEXT_NAMESPACE "FPGSquadron"

DEFINE_LOG_CATEGORY_STATIC(LogFPGSquadron, Log, All);

UFPGSquadronSubsystem* UFPGSquadronSubsystem::Get(const UObject* WorldContext)
{
	const UWorld* World = WorldContext ? WorldContext->GetWorld() : nullptr;
	const UGameInstance* GI = World ? World->GetGameInstance() : nullptr;
	return GI ? GI->GetSubsystem<UFPGSquadronSubsystem>() : nullptr;
}

void UFPGSquadronSubsystem::Initialize(FSubsystemCollectionBase& Collection)
{
	Collection.InitializeDependency<UFPGDataRegistry>();
	Super::Initialize(Collection);

	if (UGameplayStatics::DoesSaveGameExist(SlotName, 0))
	{
		Db = Cast<UFPGSquadronDb>(UGameplayStatics::LoadGameFromSlot(SlotName, 0));
	}
	if (!Db) { Db = NewObject<UFPGSquadronDb>(this); }
	Db->SaveVersion = UFPGSquadronDb::CurrentVersion;
	SyncPresets();
}

void UFPGSquadronSubsystem::InitForTest(const UFPGDataRegistry* InRegistry)
{
	TestRegistry = InRegistry;
	bPersist = false;
	Db = NewObject<UFPGSquadronDb>(this);
	SyncPresets();
}

const UFPGDataRegistry* UFPGSquadronSubsystem::Registry() const
{
	if (TestRegistry.IsValid()) { return TestRegistry.Get(); }
	const UGameInstance* GI = GetGameInstance();
	return GI ? GI->GetSubsystem<UFPGDataRegistry>() : nullptr;
}

void UFPGSquadronSubsystem::SyncPresets()
{
	const UFPGDataRegistry* Reg = Registry();
	if (!Reg || !Db) { return; }
	for (const FName PresetId : Reg->GetSquadronPresetIds())
	{
		const FFPGSquadronPresetRow* Row = Reg->FindSquadronPreset(PresetId);
		if (!Row) { continue; }
		FFPGSquadronRecord* Rec = Db->Squadrons.FindByPredicate([PresetId](const FFPGSquadronRecord& R) { return R.PresetId == PresetId; });
		if (!Rec)
		{
			Rec = &Db->Squadrons.AddDefaulted_GetRef();
			Rec->Id = PresetId.ToString();
			Rec->PresetId = PresetId;
		}
		Rec->Name = Row->Name;
		Rec->Tag = Row->Tag;
		Rec->EmblemCode = FPGEmblem::FromPreset(PresetId, Reg).ToCode();

		// 가상 부대원은 CSV 대로 다시 만들고, 실제 부대원(로컬 플레이어)은 뒤에 남깁니다. 부대장 = 첫 가상 부대원.
		TArray<FFPGSquadronMember> Real = Rec->Members.FilterByPredicate([](const FFPGSquadronMember& M) { return !M.bVirtual; });
		Rec->Members.Reset();
		TArray<FString> Names;
		Row->Members.ParseIntoArray(Names, TEXT(";"), true);
		for (const FString& N : Names)
		{
			FFPGSquadronMember& M = Rec->Members.AddDefaulted_GetRef();
			M.Id = FString::Printf(TEXT("npc-%s-%s"), *Row->Tag, *N.TrimStartAndEnd());
			M.Nickname = N.TrimStartAndEnd();
			M.bVirtual = true;
		}
		Rec->Members.Append(Real);
	}
}

void UFPGSquadronSubsystem::Commit()
{
	if (bPersist && Db && !UGameplayStatics::SaveGameToSlot(Db, SlotName, 0))
	{
		UE_LOG(LogFPGSquadron, Warning, TEXT("부대 DB 저장 실패 (%s)"), SlotName);
	}
	OnChanged.Broadcast();
}

// ── 조회 ──────────────────────────────────────────────

const TArray<FFPGSquadronRecord>& UFPGSquadronSubsystem::GetAll() const
{
	static const TArray<FFPGSquadronRecord> Empty;
	return Db ? Db->Squadrons : Empty;
}

const FFPGSquadronRecord* UFPGSquadronSubsystem::Find(const FString& SquadronId) const
{
	return Db ? Db->Squadrons.FindByPredicate([&SquadronId](const FFPGSquadronRecord& R) { return R.Id == SquadronId; }) : nullptr;
}

FFPGSquadronRecord* UFPGSquadronSubsystem::FindMutable(const FString& SquadronId)
{
	return Db ? Db->Squadrons.FindByPredicate([&SquadronId](const FFPGSquadronRecord& R) { return R.Id == SquadronId; }) : nullptr;
}

const FFPGSquadronRecord* UFPGSquadronSubsystem::FindByMember(const FString& PlayerId) const
{
	if (!Db) { return nullptr; }
	for (const FFPGSquadronRecord& R : Db->Squadrons)
	{
		if (R.Members.ContainsByPredicate([&PlayerId](const FFPGSquadronMember& M) { return M.Id == PlayerId; })) { return &R; }
	}
	return nullptr;
}

bool UFPGSquadronSubsystem::IsLeader(const FString& PlayerId) const
{
	const FFPGSquadronRecord* R = FindByMember(PlayerId);
	return R && R->LeaderId() == PlayerId;
}

FString UFPGSquadronSubsystem::BuildPlayUrlOptions() const
{
	const FFPGSquadronRecord* R = GetLocalSquadron();
	if (!R || R->EmblemCode.IsEmpty()) { return FString(); }
	return FString::Printf(TEXT("?FPGPlayEmblem=%s?FPGPlayTag=%s"), *R->EmblemCode, *R->Tag);
}

// ── 형식 ──────────────────────────────────────────────

bool UFPGSquadronSubsystem::IsValidName(const FString& InName)
{
	const FString Name = InName.TrimStartAndEnd();
	if (Name.Len() < NameMinLen || Name.Len() > NameMaxLen) { return false; }
	for (const TCHAR C : Name)
	{
		// 제어 문자·URL 구분자 금지. 한글·영문·숫자·공백·일부 기호 허용.
		if (C < 32 || C == TEXT('?') || C == TEXT('=') || C == TEXT('&') || C == TEXT('|') || C == TEXT('"')) { return false; }
	}
	return true;
}

bool UFPGSquadronSubsystem::NormalizeTag(const FString& InTag, FString& OutTag)
{
	const FString Tag = InTag.TrimStartAndEnd().ToUpper();
	if (Tag.Len() < TagMinLen || Tag.Len() > TagMaxLen) { return false; }
	for (const TCHAR C : Tag)
	{
		// 이름표는 기본 폰트(한글 없음)로 그립니다 — 영문 대문자·숫자만.
		if (!((C >= TEXT('A') && C <= TEXT('Z')) || (C >= TEXT('0') && C <= TEXT('9')))) { return false; }
	}
	OutTag = Tag;
	return true;
}

// ── 요청 ──────────────────────────────────────────────

EFPGSquadronReject UFPGSquadronSubsystem::RequestCreate(const FString& Sender, const FString& Nickname, const FString& Name,
	const FString& Tag, const FFPGEmblem& Emblem, FString* OutId)
{
	if (!Db) { return EFPGSquadronReject::NotFound; }
	if (FindByMember(Sender)) { return EFPGSquadronReject::AlreadyMember; }
	if (!IsValidName(Name)) { return EFPGSquadronReject::BadName; }
	FString CleanTag;
	if (!NormalizeTag(Tag, CleanTag)) { return EFPGSquadronReject::BadTag; }
	if (Db->Squadrons.ContainsByPredicate([&CleanTag](const FFPGSquadronRecord& R) { return R.Tag == CleanTag; }))
	{
		return EFPGSquadronReject::TagTaken;
	}
	if (FPGEmblem::Validate(Emblem, Registry()) != EFPGEmblemProblem::None) { return EFPGSquadronReject::BadEmblem; }

	FFPGSquadronRecord& R = Db->Squadrons.AddDefaulted_GetRef();
	R.Id = FString::Printf(TEXT("sq-%d"), ++Db->Serial);
	R.Name = Name.TrimStartAndEnd();
	R.Tag = CleanTag;
	R.EmblemCode = Emblem.ToCode();
	FFPGSquadronMember& Leader = R.Members.AddDefaulted_GetRef();
	Leader.Id = Sender;
	Leader.Nickname = Nickname;
	if (OutId) { *OutId = R.Id; }
	Commit();
	return EFPGSquadronReject::None;
}

EFPGSquadronReject UFPGSquadronSubsystem::RequestJoin(const FString& Sender, const FString& Nickname, const FString& SquadronId)
{
	FFPGSquadronRecord* R = FindMutable(SquadronId);
	if (!R) { return EFPGSquadronReject::NotFound; }
	if (FindByMember(Sender)) { return EFPGSquadronReject::AlreadyMember; }
	if (R->Members.Num() >= MaxMembers) { return EFPGSquadronReject::Full; }
	FFPGSquadronMember& M = R->Members.AddDefaulted_GetRef();
	M.Id = Sender;
	M.Nickname = Nickname;
	Commit();
	return EFPGSquadronReject::None;
}

EFPGSquadronReject UFPGSquadronSubsystem::RequestLeave(const FString& Sender)
{
	const FFPGSquadronRecord* Found = FindByMember(Sender);
	if (!Found) { return EFPGSquadronReject::NotMember; }
	FFPGSquadronRecord* R = FindMutable(Found->Id);
	R->Members.RemoveAll([&Sender](const FFPGSquadronMember& M) { return M.Id == Sender; });
	// 부대장이 나가면 남은 첫 사람이 부대장 (Members[0]). 아무도 없으면 해산 — 시안 부대는 남깁니다.
	if (R->Members.Num() == 0 && R->PresetId.IsNone())
	{
		const FString Id = R->Id;
		Db->Squadrons.RemoveAll([&Id](const FFPGSquadronRecord& X) { return X.Id == Id; });
	}
	Commit();
	return EFPGSquadronReject::None;
}

EFPGSquadronReject UFPGSquadronSubsystem::RequestSetEmblem(const FString& Sender, const FFPGEmblem& Emblem)
{
	const FFPGSquadronRecord* Found = FindByMember(Sender);
	if (!Found) { return EFPGSquadronReject::NotMember; }
	if (Found->LeaderId() != Sender) { return EFPGSquadronReject::NotLeader; }
	if (!Found->PresetId.IsNone()) { return EFPGSquadronReject::PresetLocked; }
	if (FPGEmblem::Validate(Emblem, Registry()) != EFPGEmblemProblem::None) { return EFPGSquadronReject::BadEmblem; }
	FFPGSquadronRecord* R = FindMutable(Found->Id);
	if (R->EmblemCode == Emblem.ToCode()) { return EFPGSquadronReject::None; }
	R->EmblemCode = Emblem.ToCode();
	++R->Version;
	Commit();
	return EFPGSquadronReject::None;
}

EFPGSquadronReject UFPGSquadronSubsystem::RequestKick(const FString& Sender, const FString& MemberId)
{
	const FFPGSquadronRecord* Found = FindByMember(Sender);
	if (!Found) { return EFPGSquadronReject::NotMember; }
	if (Found->LeaderId() != Sender) { return EFPGSquadronReject::NotLeader; }
	if (MemberId == Sender) { return RequestLeave(Sender); }
	FFPGSquadronRecord* R = FindMutable(Found->Id);
	if (R->Members.RemoveAll([&MemberId](const FFPGSquadronMember& M) { return M.Id == MemberId; }) == 0)
	{
		return EFPGSquadronReject::NotMember;
	}
	Commit();
	return EFPGSquadronReject::None;
}

FText UFPGSquadronSubsystem::RejectText(EFPGSquadronReject R)
{
	switch (R)
	{
	case EFPGSquadronReject::None:          return FText::GetEmpty();
	case EFPGSquadronReject::NotFound:      return LOCTEXT("R_NotFound", "부대를 찾을 수 없습니다.");
	case EFPGSquadronReject::AlreadyMember: return LOCTEXT("R_Already", "이미 부대에 소속돼 있습니다. 먼저 탈퇴하세요.");
	case EFPGSquadronReject::NotMember:     return LOCTEXT("R_NotMember", "소속 부대가 없습니다.");
	case EFPGSquadronReject::NotLeader:     return LOCTEXT("R_NotLeader", "부대장만 할 수 있습니다.");
	case EFPGSquadronReject::Full:          return FText::Format(LOCTEXT("R_Full", "부대 인원이 가득 찼습니다 (최대 {0}명)."), FText::AsNumber(MaxMembers));
	case EFPGSquadronReject::BadName:       return FText::Format(LOCTEXT("R_Name", "부대 이름은 {0}~{1}자입니다."), FText::AsNumber(NameMinLen), FText::AsNumber(NameMaxLen));
	case EFPGSquadronReject::BadTag:        return FText::Format(LOCTEXT("R_Tag", "태그는 영문 대문자·숫자 {0}~{1}자입니다."), FText::AsNumber(TagMinLen), FText::AsNumber(TagMaxLen));
	case EFPGSquadronReject::TagTaken:      return LOCTEXT("R_TagTaken", "이미 쓰는 태그입니다.");
	case EFPGSquadronReject::BadEmblem:     return LOCTEXT("R_Emblem", "엠블럼 조합을 확인하세요 (바탕색과 문양색은 달라야 합니다).");
	case EFPGSquadronReject::PresetLocked:  return LOCTEXT("R_Preset", "시안 부대의 엠블럼은 바꿀 수 없습니다.");
	}
	return FText::GetEmpty();
}

#undef LOCTEXT_NAMESPACE
