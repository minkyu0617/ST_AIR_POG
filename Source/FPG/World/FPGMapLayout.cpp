#include "World/FPGMapLayout.h"

#include "Engine/DataTable.h"
#include "Misc/FileHelper.h"
#include "Misc/Paths.h"

namespace FPGMapLayout
{
	const FName KindMeta(TEXT("Meta"));
	const FName KindArea(TEXT("Area"));
	const FName KindLandmark(TEXT("Landmark"));
	const FName KindCluster(TEXT("Cluster"));
	const FName KindMountain(TEXT("Mountain"));
	const FName KindWall(TEXT("Wall"));
	const FName KindGate(TEXT("Gate"));
	const FName KindRoute(TEXT("Route"));
	const FName KindPoi(TEXT("Poi"));
	const FName KindZone(TEXT("Zone"));
	const FName KindLabel(TEXT("Label"));

	FString GetDefaultCsvPath()
	{
		return FPaths::Combine(FPaths::ProjectConfigDir(), TEXT("DataTables"), TEXT("DT_MapLayout.csv"));
	}

	bool ParsePoints(const FString& Text, TArray<FVector2D>& OutPoints)
	{
		OutPoints.Reset();
		TArray<FString> Parts;
		Text.ParseIntoArray(Parts, TEXT(";"), /*CullEmpty=*/true);
		for (const FString& Part : Parts)
		{
			FString L, R;
			if (!Part.TrimStartAndEnd().Split(TEXT(":"), &L, &R)) { return false; }
			L.TrimStartAndEndInline();
			R.TrimStartAndEndInline();
			if (!L.IsNumeric() || !R.IsNumeric()) { return false; }
			OutPoints.Add(FVector2D(FCString::Atod(*L), FCString::Atod(*R)));
		}
		return OutPoints.Num() > 0;
	}

	FLinearColor ParseColor(const FString& Text, const FLinearColor& Fallback)
	{
		FString Hex = Text.TrimStartAndEnd();
		Hex.RemoveFromStart(TEXT("#"));
		if (Hex.Len() != 6) { return Fallback; }
		for (const TCHAR C : Hex)
		{
			if (!FChar::IsHexDigit(C)) { return Fallback; }
		}
		return FLinearColor(FColor::FromHex(Hex));
	}

	bool PointInPolygon(const FVector2D& P, const TArray<FVector2D>& Poly)
	{
		bool bInside = false;
		for (int32 i = 0, j = Poly.Num() - 1; i < Poly.Num(); j = i++)
		{
			const FVector2D& A = Poly[i];
			const FVector2D& B = Poly[j];
			if (((A.Y > P.Y) != (B.Y > P.Y)) &&
				(P.X < (B.X - A.X) * (P.Y - A.Y) / (B.Y - A.Y) + A.X))
			{
				bInside = !bInside;
			}
		}
		return bInside;
	}

	double DistanceToPolyline(const FVector2D& P, const TArray<FVector2D>& Line)
	{
		if (Line.Num() == 0) { return TNumericLimits<double>::Max(); }
		if (Line.Num() == 1) { return FVector2D::Distance(P, Line[0]); }

		double Best = TNumericLimits<double>::Max();
		for (int32 i = 0; i + 1 < Line.Num(); ++i)
		{
			const FVector2D A = Line[i], B = Line[i + 1];
			const FVector2D AB = B - A;
			const double Len2 = AB.SizeSquared();
			const double T = Len2 > 0.0 ? FMath::Clamp(FVector2D::DotProduct(P - A, AB) / Len2, 0.0, 1.0) : 0.0;
			Best = FMath::Min(Best, FVector2D::Distance(P, A + AB * T));
		}
		return Best;
	}

	bool LoadAll(const FString& CsvPath, TMap<FName, FMapData>& OutMaps, TArray<FString>& OutErrors)
	{
		OutMaps.Reset();

		FString Csv;
		if (!FFileHelper::LoadFileToString(Csv, *CsvPath))
		{
			OutErrors.Add(FString::Printf(TEXT("DT_MapLayout 을 읽을 수 없습니다 (%s)"), *CsvPath));
			return false;
		}

		UDataTable* Table = NewObject<UDataTable>(GetTransientPackage(), NAME_None, RF_Transient);
		Table->RowStruct = FFPGMapLayoutRow::StaticStruct();
		for (const FString& Error : Table->CreateTableFromCSVString(Csv))
		{
			OutErrors.Add(FString::Printf(TEXT("DT_MapLayout: %s"), *Error));
		}

		Table->ForeachRow<FFPGMapLayoutRow>(TEXT("FPGMapLayout"), [&](const FName& Key, const FFPGMapLayoutRow& Row)
		{
			FMapData& Map = OutMaps.FindOrAdd(Row.MapId);
			Map.MapId = Row.MapId;
			Map.Rows.Add(Row);
			Map.RowIds.Add(Key);

			if (Row.Kind == KindMeta)
			{
				// Meta: Width = m/px, Points = 원점(px)[;맵 크기(px)], Color = 바닥색, Height = 격자(m), Count = 시드
				TArray<FVector2D> Pts;
				if (ParsePoints(Row.Points, Pts))
				{
					Map.Frame.OriginPx = Pts[0];
					if (Pts.Num() >= 2 && Pts[1].X > 0.0 && Pts[1].Y > 0.0) { Map.CanvasPx = Pts[1]; }   // 맵 크기 (D-69)
				}
				if (Row.Width > 0.f)  { Map.Frame.MetersPerPx = Row.Width; }
				if (Row.Height > 0.f) { Map.TileMeters = Row.Height; }
				Map.Seed = Row.Count;
				Map.GroundColor = ParseColor(Row.Color, Map.GroundColor);
			}
		});

		Table->MarkAsGarbage();
		return OutErrors.Num() == 0;
	}

	bool Validate(const FMapData& Map, TArray<FString>& OutErrors)
	{
		const int32 Before = OutErrors.Num();
		const FString Id = Map.MapId.ToString();

		static const TSet<FName> Kinds = { KindMeta, KindArea, KindLandmark, KindCluster, KindMountain,
			KindWall, KindGate, KindRoute, KindPoi, KindZone, KindLabel };
		static const TSet<FName> LabelTypes = { TEXT("District"), TEXT("Town"), TEXT("Water"), TEXT("Peak"), TEXT("Sight"), TEXT("Park"), TEXT("Road"), TEXT("Bridge") };
		static const TSet<FName> PoiTypes = { TEXT("RepairBay"), TEXT("WeaponShop"), TEXT("AircraftStore") };

		int32 Metas = 0, Starts = 0, Finishes = 0, Boundaries = 0, TeamBases = 0;
		for (const FFPGMapLayoutRow& Row : Map.Rows)
		{
			if (!Kinds.Contains(Row.Kind))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: 알 수 없는 Kind '%s'"), *Id, *Row.Kind.ToString()));
				continue;
			}

			TArray<FVector2D> Pts;
			if (!ParsePoints(Row.Points, Pts))
			{
				OutErrors.Add(FString::Printf(TEXT("%s: %s '%s' 의 Points 형식 오류 — \"x:y;x:y\""),
					*Id, *Row.Kind.ToString(), *Row.Label));
				continue;
			}

			auto Need = [&](int32 Min, const TCHAR* What)
			{
				if (Pts.Num() < Min)
				{
					OutErrors.Add(FString::Printf(TEXT("%s: %s '%s' 는 점이 %d개 이상 필요 (%s)"),
						*Id, *Row.Kind.ToString(), *Row.Label, Min, What));
				}
			};

			if (Row.Kind == KindMeta)
			{
				++Metas;
				if (Row.Width <= 0.f) { OutErrors.Add(FString::Printf(TEXT("%s: Meta.Width(m/px)는 0보다 커야 합니다"), *Id)); }
			}
			else if (Row.Kind == KindArea)
			{
				if (Row.Shape == TEXT("Polygon")) { Need(3, TEXT("다각형")); }
				else if (Row.Shape == TEXT("Ellipse")) { Need(2, TEXT("중심;반지름")); }
				else if (Row.Shape == TEXT("River")) { Need(2, TEXT("강 중심선")); if (Row.Width <= 0.f) { OutErrors.Add(FString::Printf(TEXT("%s: River '%s' 폭이 0"), *Id, *Row.Label)); } }
				else { OutErrors.Add(FString::Printf(TEXT("%s: Area Shape '%s' 는 Polygon/Ellipse/River 중 하나"), *Id, *Row.Shape.ToString())); }
			}
			else if (Row.Kind == KindLandmark || Row.Kind == KindMountain)
			{
				Need(Row.Shape == TEXT("Bridge") ? 2 : 1, TEXT("위치"));
				// 다리는 갑판 고도(Altitude), 고리는 지름(Width)이 크기를 정합니다.
				const bool bSizedByWidth = Row.Shape == TEXT("Bridge") || Row.Shape == TEXT("Ring");
				if (!bSizedByWidth && Row.Height <= 0.f)
				{
					OutErrors.Add(FString::Printf(TEXT("%s: %s '%s' 높이가 0"), *Id, *Row.Kind.ToString(), *Row.Label));
				}
			}
			else if (Row.Kind == KindWall || Row.Kind == KindRoute)
			{
				Need(2, TEXT("선"));
			}
			else if (Row.Kind == KindGate)
			{
				if (Row.Shape == TEXT("Start")) { ++Starts; }
				if (Row.Shape == TEXT("Finish")) { ++Finishes; }
				if (Row.Width <= 0.f) { OutErrors.Add(FString::Printf(TEXT("%s: Gate '%s' 폭이 0"), *Id, *Row.Label)); }
			}
			else if (Row.Kind == KindPoi)
			{
				if (!PoiTypes.Contains(Row.Shape))
				{
					OutErrors.Add(FString::Printf(TEXT("%s: Poi Shape '%s' 는 DT_Poi.Type 중 하나여야 합니다"), *Id, *Row.Shape.ToString()));
				}
				// docs/05 §5.1 — POI 는 L2(5,000~9,000 m) 전용층.
				if (Row.Altitude < 5000.f || Row.Altitude > 9000.f)
				{
					OutErrors.Add(FString::Printf(TEXT("%s: POI '%s' 고도 %.0fm 가 L2(5,000~9,000m) 밖"), *Id, *Row.Label, Row.Altitude));
				}
			}
			else if (Row.Kind == KindLabel)
			{
				// 전체 지도 지명 (D-69)
				Need(Row.Shape == TEXT("Road") ? 2 : 1, TEXT("지명 위치 (길 이름은 방향까지 2점)"));
				if (!LabelTypes.Contains(Row.Shape)) { OutErrors.Add(FString::Printf(TEXT("%s: Label '%s' 의 Shape '%s' 모름"), *Id, *Row.Label, *Row.Shape.ToString())); }
				if (Row.Label.IsEmpty() || Row.Count < 0 || Row.Count > 3) { OutErrors.Add(FString::Printf(TEXT("%s: Label '%s' 는 이름과 등급(Count 0~3)이 필요"), *Id, *Row.Label)); }
			}
			else if (Row.Kind == KindZone && Row.Shape == TEXT("Boundary"))
			{
				++Boundaries;
			}
			else if (Row.Kind == KindZone && Row.Shape == TEXT("TeamBase"))
			{
				// 팀전 거점 링 (D-37) — Count = 팀 번호(0 레드 · 1 블루), Width = 링 지름, Height = 골인 판정 두께.
				Need(1, TEXT("위치"));
				if (Row.Width <= 0.f || Row.Height <= 0.f) { OutErrors.Add(FString::Printf(TEXT("%s: TeamBase '%s' 지름·두께가 0"), *Id, *Row.Label)); }
				if (Row.Count < 0 || Row.Count > 1) { OutErrors.Add(FString::Printf(TEXT("%s: TeamBase '%s' Count(팀) 는 0 또는 1"), *Id, *Row.Label)); }
				if ((TeamBases & (1 << FMath::Clamp(Row.Count, 0, 1))) != 0) { OutErrors.Add(FString::Printf(TEXT("%s: 팀 %d 거점이 둘 이상"), *Id, Row.Count)); }
				TeamBases |= 1 << FMath::Clamp(Row.Count, 0, 1);
			}
			// 우주 맵 (D-36) — 소행성대는 다각형 띠 + 고도 범위, 별 하늘은 거리·개수가 있어야 합니다
			else if (Row.Kind == KindCluster && Row.Shape == TEXT("Asteroid"))
			{
				Need(3, TEXT("소행성대 다각형"));
				if (Row.Width <= 0.f || Row.Height <= Row.Altitude)
				{
					OutErrors.Add(FString::Printf(TEXT("%s: Asteroid '%s' — Width(최대 지름)>0, Height(최고 고도)>Altitude(최저 고도) 필요"), *Id, *Row.Label));
				}
			}
			else if (Row.Kind == KindZone && Row.Shape == TEXT("Space"))
			{
				if (Row.Width <= 0.f || Row.Count <= 0)
				{
					OutErrors.Add(FString::Printf(TEXT("%s: Space — Width(별 거리 m)·Count(별 수)는 0보다 커야 합니다"), *Id));
				}
			}
		}

		if (Metas != 1) { OutErrors.Add(FString::Printf(TEXT("%s: Meta 행은 정확히 1개여야 합니다 (%d)"), *Id, Metas)); }
		if (Starts != 1) { OutErrors.Add(FString::Printf(TEXT("%s: Start 게이트는 정확히 1개여야 합니다 (%d)"), *Id, Starts)); }
		// 레이스는 결승이, 전투는 공역 경계가 있어야 맵이 성립합니다.
		if (Finishes == 0 && Boundaries == 0)
		{
			OutErrors.Add(FString::Printf(TEXT("%s: Finish 게이트(레이스) 또는 Boundary 구역(전투)이 필요합니다"), *Id));
		}

		// 팀전 거점은 없거나(팀전 불가 맵) 두 팀 다 있어야 합니다.
		if (TeamBases != 0 && TeamBases != 3) { OutErrors.Add(FString::Printf(TEXT("%s: TeamBase 는 팀 0·1 둘 다 있어야 합니다"), *Id)); }

		return OutErrors.Num() == Before;
	}
}
