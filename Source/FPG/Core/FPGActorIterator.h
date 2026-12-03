#pragma once

#include "CoreMinimal.h"
#include "Engine/World.h"
#include "UObject/UObjectIterator.h"

/**
 * TActorIterator 대신 쓰는 액터 순회 (2026-12-03).
 *
 * 엔진 TActorIterator 는 만들 때마다 월드의 OnActorSpawned 에 처리기를 붙였다 뗍니다.
 * 매 프레임 여러 곳에서 이것을 만들던 중, 그 생성자(FActorIteratorState) 안에서 간헐적인 스택 손상
 * 크래시가 났습니다 (자동 촬영·경기 테스트에서 약 5 회에 1 회, 콜스택은 항상 FActorIteratorState).
 * 이 순회기는 월드에 아무것도 등록하지 않고 객체 해시에서 그 시점의 목록을 복사합니다.
 *
 * 사용법은 TActorIterator 와 같습니다: for (TFPGActorIterator<AFoo> It(World); It; ++It) { It->...; *It; }
 * 차이: 순회 중에 새로 생긴 액터는 포함하지 않습니다 (지금 코드는 그것에 기대지 않습니다).
 */
// 첫 원소에서 바로 return 하는 루프(for (...) { return *It; })에서 ++ 가 도달 불가 경고(C4702)를 냅니다.
#ifdef _MSC_VER
#pragma warning(push)
#pragma warning(disable : 4702)
#endif

template <typename T>
class TFPGActorIterator
{
public:
	explicit TFPGActorIterator(const UWorld* World)
	{
		if (!World) { return; }
		for (TObjectIterator<T> It; It; ++It)
		{
			T* Actor = *It;
			if (IsValid(Actor) && Actor->GetWorld() == World) { Items.Add(Actor); }
		}
	}

	explicit operator bool() const { return Items.IsValidIndex(Index); }
	TFPGActorIterator& operator++() { ++Index; return *this; }
	T* operator*() const { return Items[Index]; }
	T* operator->() const { return Items[Index]; }

private:
	TArray<T*, TInlineAllocator<16>> Items;
	int32 Index = 0;
};

#ifdef _MSC_VER
#pragma warning(pop)
#endif
