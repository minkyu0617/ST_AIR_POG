#!/usr/bin/env python3
"""FPG 밸런스 데이터 검증 — ValidateAll()의 선행 구현.

docs/17 §17.14의 검증 규칙 10종 중 **데이터만으로 판정 가능한 것**을 구현합니다.
엔진 프로젝트가 생기기 전부터 CI에서 돌려 CSV 오류를 즉시 잡는 것이 목적입니다.

엔진이 들어오면 이 규칙들을 C++ `UFPGDataRegistry::ValidateAll()`로 옮기고,
에셋·문자열 테이블이 필요한 V3·V4·V7을 추가하십시오.
그때까지 이 스크립트가 유일한 안전망입니다.

사용법:
    python Tools/validate_data.py                 # 저장소 루트에서
    python Tools/validate_data.py --dir <경로>     # CSV 폴더 직접 지정

종료 코드: 0 = 전부 통과, 1 = 하나 이상 실패
"""

from __future__ import annotations

import argparse
import csv
import io
import re
import sys
from pathlib import Path

# ── docs/17 §17.2 열거형 ──────────────────────────────────────
ITEM_GRADE = {"Common", "Rare", "Epic", "Legendary"}
ITEM_CATEGORY = {"Gun", "Attack", "Defense", "Utility", "RaceOnly", "Role"}
MODE_MASK = {"All", "BattleOnly", "SpeedOnly", "SingleOnly"}
POI_TYPE = {"AircraftStore", "WeaponShop", "RepairBay"}
GAME_MODE = {
    "SingleEndurance", "SingleTimeAttack",
    "SpeedSolo", "SpeedTeam", "BattleFFA", "BattleTeam",
}

# 기체 스탯 5종 — 합계가 반드시 100 (P8: P2W 방지)
AIRCRAFT_STATS = ("Speed", "Accel", "Turn", "Durability", "BoostPower")

EXPECTED_TABLES = [
    "DT_Aircraft", "DT_Item", "DT_Module", "DT_Poi", "DT_Map", "DT_Mode",
    "DT_Economy", "DT_CombatTuning", "DT_Progression", "DT_LevelCurve", "DT_ItemDropRate",
    "DT_Enemy", "DT_DifficultyScaling", "DT_Flight", "DT_Health",
    "DT_MapLayout",  # 레벨 배치 데이터 (docs/05 §5.6) — 상세 규칙은 C++ 테스트 FPG.World.MapLayout
    "DT_Pilot", "DT_PilotGear",  # 조종사·헬멧/옷 (D-34, docs/17 §17.15) — 외형 전용
    "DT_Emblem", "DT_Team", "DT_Squadron",  # 부대 엠블럼·팀 색·시안 부대 (D-35, docs/17 §17.16) — 외형 전용
    "DT_TeamRole",  # 팀전 역할 (시나리오 등장인물의 Role 참조용)
    "DT_Paint",  # 기체 도장 (D-38, docs/17 §17.17) — 외형 전용
    "DT_Scenario", "DT_ScenarioCast", "DT_ScenarioLine",  # 시나리오 모드 (D-42, docs/17 §17.18, docs/19)
    "DT_ScenarioFaction",  # 시나리오 소속 부대 선택 (D-44)
]

SCENARIO_OBJECTIVES = {"Destroy", "Survive", "Boss", "Reach", "Defend"}
SCENARIO_TRIGGERS = {"Briefing", "Intro", "Start", "Wave2", "Wave3", "Boss",
                     "Half", "Danger", "Ally", "Win", "Lose", "Outro"}

EMBLEM_KINDS = {"Frame", "Symbol", "Color"}
TEAM_MAX = 5  # docs/04 — 최대 5팀

PILOT_GEAR_SLOT = {"Helmet", "Suit"}
# 조종사·장비 표에 있으면 안 되는 열 — P8 (조종사는 외형만, 능력치 없음)
PILOT_FORBIDDEN_COLUMNS = set(AIRCRAFT_STATS) | {"BaseHP", "MaxSpeed", "StatModifiers", "CoinPrice", "InGamePrice"}

# DT_Flight가 반드시 담고 있어야 하는 키. SimulateMove()가 전부 참조하므로
# 하나라도 빠지면 비행이 기본값으로 조용히 돌아갑니다 (P5 위반).
REQUIRED_FLIGHT_KEYS = {
    "CRUISE_SPEED", "ACCEL_THRUST", "DECEL_BRAKE", "THROTTLE_RATE",
    "ROLL_MAX_ANGLE", "BANK_TURN_RATE_AT_30DEG", "BANK_TURN_RATE_AT_75DEG",
    "ATTITUDE_INERTIA_SEC", "SPEED_LOSS_ROLL_PCT", "SPEED_LOSS_VECTOR_PCT",
    "SPEED_LOSS_MAX_PCT", "DIVE_ACCEL_BONUS", "DIVE_ACCEL_REF_PITCH",
    "STALL_SPEED", "STALL_ENTER_SEC", "STALL_RECOVER_SPEED",
    "STALL_INPUT_SCALE", "STALL_NOSE_DOWN_RATE",
    "ALTITUDE_CEILING_M", "ALTITUDE_CEILING_POWER_MULT",
}

# DT_Health가 반드시 담고 있어야 하는 키. FFPGHealthTuning의 필드와 1:1.
REQUIRED_HEALTH_KEYS = {
    "DAMAGED_THRESHOLD_PCT", "CRITICAL_THRESHOLD_PCT",
    "DAMAGED_MAX_SPEED_MULT", "DAMAGED_TURN_RATE_MULT",
    "CRITICAL_MAX_SPEED_MULT", "CRITICAL_TURN_RATE_MULT",
    "TERRAIN_COLLISION_DAMAGE",
    "DAMAGE_COOLDOWN_SEC", "SPAWN_INVULNERABILITY_SEC",
}


class Report:
    """규칙별 결과를 모아 한 번에 출력합니다."""

    def __init__(self) -> None:
        self.failures: list[tuple[str, str]] = []
        self.skipped: list[tuple[str, str]] = []
        self.passed: list[str] = []

    def fail(self, rule: str, message: str) -> None:
        self.failures.append((rule, message))

    def skip(self, rule: str, reason: str) -> None:
        self.skipped.append((rule, reason))

    def ok(self, rule: str) -> None:
        self.passed.append(rule)

    def finish(self, rule: str) -> None:
        """해당 규칙에서 실패가 하나도 안 나왔으면 통과로 기록합니다."""
        if not any(r == rule for r, _ in self.failures):
            self.ok(rule)


def load_csv(path: Path, report: Report) -> list[dict[str, str]]:
    """CSV를 읽고 파일 수준 규약을 검사합니다."""
    raw = path.read_bytes()

    # F1. UTF-8 BOM 금지.
    #     git은 BOM을 정규화해 주지 않고, BOM이 있으면 첫 열 이름이
    #     "﻿Id"가 되어 언리얼 임포트와 이 스크립트가 모두 깨집니다.
    #     Excel에서 "CSV UTF-8"로 저장하면 BOM이 붙으므로 실제로 자주 발생합니다.
    if raw.startswith(b"\xef\xbb\xbf"):
        report.fail("F1", f"{path.name}: UTF-8 BOM이 있습니다. BOM 없이 저장하십시오")
        raw = raw[3:]

    text = raw.decode("utf-8")

    # C1. '#' 주석 행 금지.
    #     docs/17 §17.1은 '#' 주석을 규약으로 두지만, 언리얼 내장 DataTable
    #     임포터는 첫 행을 무조건 헤더로 읽습니다. 선행 주석이 있으면
    #     에디터에서만 깨지고 CI는 통과하는 최악의 조합이 되므로 여기서 막습니다.
    #     (커스텀 로더를 도입하기로 결정하면 이 검사를 제거하십시오)
    for i, line in enumerate(text.splitlines(), start=1):
        if line.startswith("#"):
            report.fail(
                "C1",
                f"{path.name}:{i}: '#' 주석 행은 언리얼 내장 임포터가 헤더로 읽어 깨집니다",
            )

    rows = list(csv.DictReader(io.StringIO(text)))

    # 줄바꿈(CRLF)은 검사하지 않습니다. .gitattributes의 `* text=auto eol=lf`가
    # 커밋 시 정규화하므로 작업 트리 상태로 실패시키면 거짓 양성이 됩니다.
    return rows


def to_int(value: str, default: int | None = None) -> int | None:
    try:
        return int(value)
    except (TypeError, ValueError):
        return default


def to_float(value: str, default: float | None = None) -> float | None:
    try:
        return float(value)
    except (TypeError, ValueError):
        return default


# ── docs/17 §17.14 규칙 ───────────────────────────────────────

def rule_v1_unique_ids(tables: dict[str, list[dict]], report: Report) -> None:
    """V1. 모든 Id가 표 안에서 유일한가."""
    for name, rows in tables.items():
        if not rows:
            continue
        key = "Id" if "Id" in rows[0] else ("Context" if "Context" in rows[0]
                                            else ("Level" if "Level" in rows[0] else None))
        if key is None:
            report.fail("V1", f"{name}: 기본 키 열(Id/Context/Level)을 찾을 수 없습니다")
            continue
        seen: dict[str, int] = {}
        for i, row in enumerate(rows, start=2):  # 2 = 헤더 다음 행
            v = row.get(key, "")
            if v in seen:
                report.fail("V1", f"{name}:{i}: {key}='{v}' 중복 (최초 {seen[v]}행)")
            else:
                seen[v] = i
    report.finish("V1")


def rule_v2_stat_sum(tables: dict[str, list[dict]], report: Report) -> None:
    """V2. DT_Aircraft의 스탯 5개 합이 정확히 100인가.

    P8(P2W 금지)의 기계적 방어선입니다. 이 검사가 없으면 상위호환 기체가
    조용히 들어오고, 멀티 게임에서 그것은 리뷰를 파괴합니다.
    """
    for i, row in enumerate(tables.get("DT_Aircraft", []), start=2):
        vals = [to_int(row.get(s, "")) for s in AIRCRAFT_STATS]
        if any(v is None for v in vals):
            report.fail("V2", f"DT_Aircraft:{i}: {row.get('Id')} 스탯에 숫자가 아닌 값")
            continue
        total = sum(vals)  # type: ignore[arg-type]
        if total != 100:
            detail = ", ".join(f"{s}={v}" for s, v in zip(AIRCRAFT_STATS, vals))
            report.fail("V2", f"DT_Aircraft:{i}: {row.get('Id')} 스탯 합 {total} (기대 100) — {detail}")
    report.finish("V2")


def rule_v5_supported_modes(tables: dict[str, list[dict]], report: Report) -> None:
    """V5. DT_Map.SupportedModes의 모드가 DT_Mode에 존재하는가."""
    known = {r.get("Id", "") for r in tables.get("DT_Mode", [])}
    if not known:
        report.skip("V5", "DT_Mode가 비어 있어 검사 불가")
        return
    for i, row in enumerate(tables.get("DT_Map", []), start=2):
        for mode in filter(None, row.get("SupportedModes", "").split("|")):
            if mode not in known:
                report.fail("V5", f"DT_Map:{i}: {row.get('Id')} 가 존재하지 않는 모드 '{mode}' 참조")
    report.finish("V5")


def rule_v6_drop_rate(tables: dict[str, list[dict]], report: Report) -> None:
    """V6. DT_ItemDropRate 각 행의 합이 100인가."""
    cols = ("Common", "Rare", "Epic", "Legendary")
    for i, row in enumerate(tables.get("DT_ItemDropRate", []), start=2):
        vals = [to_int(row.get(c, "")) for c in cols]
        if any(v is None for v in vals):
            report.fail("V6", f"DT_ItemDropRate:{i}: {row.get('Context')} 에 숫자가 아닌 값")
            continue
        total = sum(vals)  # type: ignore[arg-type]
        if total != 100:
            report.fail("V6", f"DT_ItemDropRate:{i}: {row.get('Context')} 합 {total} (기대 100)")
    report.finish("V6")


def rule_v8_unlock_level(tables: dict[str, list[dict]], report: Report) -> None:
    """V8. UnlockLevel이 DT_LevelCurve 범위 안인가.

    UnlockLevel=0은 '기본 제공'을 뜻하므로 곡선에 없는 것이 정상입니다(D-14).
    """
    levels = {r.get("Level", "") for r in tables.get("DT_LevelCurve", [])}
    if not levels:
        report.skip("V8", "DT_LevelCurve가 비어 있어 검사 불가")
        return
    for name in ("DT_Aircraft", "DT_Module", "DT_Pilot", "DT_PilotGear"):
        for i, row in enumerate(tables.get(name, []), start=2):
            ul = row.get("UnlockLevel", "")
            if ul == "0":
                continue  # 기본 제공
            if ul not in levels:
                report.fail("V8", f"{name}:{i}: {row.get('Id')} UnlockLevel={ul} 이 DT_LevelCurve에 없음")
    report.finish("V8")


def rule_v9_speed_order(tables: dict[str, list[dict]], report: Report) -> None:
    """V9. MinSpeed < MaxSpeed < BoostSpeed 인가."""
    for i, row in enumerate(tables.get("DT_Aircraft", []), start=2):
        mn, mx, bs = (to_float(row.get(k, "")) for k in ("MinSpeed", "MaxSpeed", "BoostSpeed"))
        if None in (mn, mx, bs):
            report.fail("V9", f"DT_Aircraft:{i}: {row.get('Id')} 속도 값에 숫자가 아닌 값")
            continue
        if not (mn < mx < bs):  # type: ignore[operator]
            report.fail(
                "V9",
                f"DT_Aircraft:{i}: {row.get('Id')} 속도 순서 위반 "
                f"(Min={mn}, Max={mx}, Boost={bs})",
            )
    report.finish("V9")


def rule_v10_mode_mask(tables: dict[str, list[dict]], report: Report) -> None:
    """V10. ModeMask가 SpeedOnly인 아이템이 전투 드롭에 섞이지 않는가 — **대리 검사**.

    원 규칙은 '전투 드롭 테이블'을 대상으로 하지만, 현재 DT_ItemDropRate는
    아이템별이 아니라 (Context x Grade) 확률표라 직접 검사할 대상이 없습니다.
    드롭 로직이 구현되면 원 규칙으로 교체하십시오.

    대신 지금 확인 가능한 정합성을 봅니다: Category=RaceOnly 인 아이템은
    ModeMask도 SpeedOnly 여야 합니다. 둘이 어긋나면 레이스 전용 아이템이
    전투에 등장하거나 그 반대가 됩니다.
    """
    for i, row in enumerate(tables.get("DT_Item", []), start=2):
        cat, mask = row.get("Category", ""), row.get("ModeMask", "")
        if cat == "RaceOnly" and mask != "SpeedOnly":
            report.fail("V10", f"DT_Item:{i}: {row.get('Id')} Category=RaceOnly 인데 ModeMask={mask}")
        if mask == "SpeedOnly" and cat != "RaceOnly":
            report.fail("V10", f"DT_Item:{i}: {row.get('Id')} ModeMask=SpeedOnly 인데 Category={cat}")
    report.finish("V10")


# ── 추가 검사 (docs/17에 없지만 데이터만으로 가능한 것) ────────

def extra_enums(tables: dict[str, list[dict]], report: Report) -> None:
    """E1. 열거형 열의 값이 docs/17 §17.2에 정의된 것인가.

    열거형을 문자열로 저장하기로 한 결정(§17.2)의 대가는 오타가 컴파일에
    잡히지 않는다는 것입니다. 그 구멍을 여기서 막습니다.
    """
    checks = [
        ("DT_Item", "Category", ITEM_CATEGORY),
        ("DT_Item", "Grade", ITEM_GRADE),
        ("DT_Item", "ModeMask", MODE_MASK),
        ("DT_Poi", "Type", POI_TYPE),
    ]
    for table, col, allowed in checks:
        for i, row in enumerate(tables.get(table, []), start=2):
            v = row.get(col, "")
            if v not in allowed:
                report.fail("E1", f"{table}:{i}: {row.get('Id')} {col}='{v}' 는 정의되지 않은 값")

    for i, row in enumerate(tables.get("DT_Mode", []), start=2):
        v = row.get("Id", "")
        if v not in GAME_MODE:
            report.fail("E1", f"DT_Mode:{i}: Id='{v}' 가 EGameMode에 없음")
    report.finish("E1")


def extra_level_curve(tables: dict[str, list[dict]], report: Report) -> None:
    """E2. 레벨 곡선의 내부 정합성 (D-14).

    docs/17의 최초 표본은 RequiredXP와 CumulativeXP가 서로 모순이었습니다.
    같은 일이 재발하면 언락 시점이 조용히 어긋나므로 기계적으로 막습니다.
    """
    rows = tables.get("DT_LevelCurve", [])
    if not rows:
        report.skip("E2", "DT_LevelCurve가 비어 있어 검사 불가")
        return

    running = 0
    prev_level = None
    prev_required = None
    for i, row in enumerate(rows, start=2):
        level = to_int(row.get("Level", ""))
        required = to_int(row.get("RequiredXP", ""))
        cumulative = to_int(row.get("CumulativeXP", ""))
        if None in (level, required, cumulative):
            report.fail("E2", f"DT_LevelCurve:{i}: 숫자가 아닌 값")
            continue

        # 레벨 번호가 1부터 빠짐없이 이어지는가
        if prev_level is not None and level != prev_level + 1:
            report.fail("E2", f"DT_LevelCurve:{i}: 레벨 {prev_level} 다음이 {level} — 중간이 비었습니다")
        prev_level = level

        # 곡선이 역행하지 않는가
        if prev_required is not None and required < prev_required:  # type: ignore[operator]
            report.fail("E2", f"DT_LevelCurve:{i}: L{level} 요구 XP {required} 가 이전 {prev_required} 보다 작음")
        prev_required = required

        # 누적이 실제 합과 일치하는가
        running += required  # type: ignore[operator]
        if running != cumulative:
            report.fail("E2", f"DT_LevelCurve:{i}: L{level} 누적 {cumulative} (계산값 {running})")

    if rows and to_int(rows[0].get("Level", "")) != 1:
        report.fail("E2", "DT_LevelCurve: 첫 행이 Level=1 이 아닙니다")
    report.finish("E2")


def _check_value_table(tables: dict[str, list[dict]], report: Report,
                       rule: str, table: str, required: set[str], used_by: str) -> None:
    """`Id,Value` 표의 키가 코드가 읽는 것과 정확히 일치하는지 양방향 검사.

    빠진 키가 있으면 C++ 구조체의 하드코딩 기본값이 조용히 쓰입니다.
    그러면 CSV를 고쳐도 게임이 안 변하는, 원인 찾기 어려운 상황이 됩니다. (P5)
    반대로 코드가 읽지 않는 키는 오타이거나 죽은 값이므로 그것도 실패시킵니다.
    """
    rows = tables.get(table, [])
    if not rows:
        report.skip(rule, f"{table}가 비어 있어 검사 불가")
        return

    present = {r.get("Id", "") for r in rows}
    for key in sorted(required - present):
        report.fail(rule, f"{table}: '{key}' 누락 — {used_by}가 참조하는 값입니다")
    for key in sorted(present - required):
        report.fail(rule, f"{table}: '{key}' 는 코드가 읽지 않는 값입니다 (오타 또는 미사용)")

    for i, row in enumerate(rows, start=2):
        if to_float(row.get("Value", "")) is None:
            report.fail(rule, f"{table}:{i}: {row.get('Id')} Value가 숫자가 아님")
    report.finish(rule)


def extra_flight_keys(tables: dict[str, list[dict]], report: Report) -> None:
    """E4. DT_Flight에 SimulateMove()가 참조하는 키가 전부 있는가."""
    _check_value_table(tables, report, "E4", "DT_Flight", REQUIRED_FLIGHT_KEYS, "SimulateMove()")


def extra_health_keys(tables: dict[str, list[dict]], report: Report) -> None:
    """E5. DT_Health에 FFPGHealthTuning이 참조하는 키가 전부 있는가."""
    _check_value_table(tables, report, "E5", "DT_Health", REQUIRED_HEALTH_KEYS, "FFPGHealthTuning")

    # 구간 임계값의 순서가 뒤집히면 손상 상태 판정이 통째로 어긋납니다.
    rows = {r.get("Id", ""): to_float(r.get("Value", "")) for r in tables.get("DT_Health", [])}
    damaged = rows.get("DAMAGED_THRESHOLD_PCT")
    critical = rows.get("CRITICAL_THRESHOLD_PCT")
    if damaged is not None and critical is not None and not (0 < critical < damaged <= 100):
        report.fail("E5",
                    f"DT_Health: 임계값 순서가 잘못됐습니다 "
                    f"(0 < 심각 {critical} < 손상 {damaged} <= 100 이어야 함)")
    report.finish("E5")


def extra_pilots(tables: dict[str, list[dict]], report: Report) -> None:
    """E7. 조종사·장비 (D-34) — 능력치 열 금지(P8), 슬롯 값, 기본 장비·짝 기체 참조, 색 형식."""
    import re
    pilots, gear = tables.get("DT_Pilot", []), tables.get("DT_PilotGear", [])
    for name, rows in (("DT_Pilot", pilots), ("DT_PilotGear", gear)):
        if rows:
            bad = PILOT_FORBIDDEN_COLUMNS & set(rows[0].keys())
            if bad:
                report.fail("E7", f"{name}: 능력치·가격 열 {sorted(bad)} — 조종사·장비는 외형 전용 (P8)")
    slot_of = {}
    hexre = re.compile(r"^([0-9A-Fa-f]{6}|PILOT)?$")
    for i, row in enumerate(gear, start=2):
        if row.get("Slot") not in PILOT_GEAR_SLOT:
            report.fail("E7", f"DT_PilotGear:{i}: {row.get('Id')} Slot='{row.get('Slot')}' 는 Helmet·Suit 가 아님")
        slot_of[row.get("Id")] = row.get("Slot")
        for col in ("Color1", "Color2", "Color3"):
            if not hexre.match(row.get(col, "")):
                report.fail("E7", f"DT_PilotGear:{i}: {row.get('Id')} {col}='{row.get(col)}' 는 RRGGBB·PILOT 이 아님")
        if row.get("Slot") == "Helmet" and "{CS}" in row.get("MeshPath", ""):
            report.fail("E7", f"DT_PilotGear:{i}: 헬멧은 공용 메시 (맞춤은 DT_Pilot.HelmetFit) — {{CS}} 금지")
    aircraft = {r.get("Id") for r in tables.get("DT_Aircraft", [])}
    for i, row in enumerate(pilots, start=2):
        pid = row.get("Id")
        if slot_of.get(row.get("DefaultHelmet")) != "Helmet":
            report.fail("E7", f"DT_Pilot:{i}: {pid} DefaultHelmet='{row.get('DefaultHelmet')}' 가 DT_PilotGear 헬멧이 아님")
        if slot_of.get(row.get("DefaultSuit")) != "Suit":
            report.fail("E7", f"DT_Pilot:{i}: {pid} DefaultSuit='{row.get('DefaultSuit')}' 가 DT_PilotGear 옷이 아님")
        if row.get("PairAircraft") not in aircraft:
            report.fail("E7", f"DT_Pilot:{i}: {pid} PairAircraft='{row.get('PairAircraft')}' 가 DT_Aircraft 에 없음")
        if not re.match(r"^[0-9A-Fa-f]{6}$", row.get("SignatureColor", "")):
            report.fail("E7", f"DT_Pilot:{i}: {pid} SignatureColor 형식 오류")
        fit = row.get("HelmetFit", "")
        if fit and len(fit.split(";")) not in (4, 5):
            report.fail("E7", f"DT_Pilot:{i}: {pid} HelmetFit='{fit}' 는 X;Y;Z;Scale[;Yaw]")
    report.finish("E7")


def _polygons(shape: str) -> list[tuple[bool, list[tuple[float, float]]]] | None:
    """DT_Emblem.Shape → [(장식?, [(x, y)…])…]. 형식 오류면 None."""
    out = []
    for chunk in shape.split("/"):
        chunk = chunk.strip()
        if not chunk:
            continue
        accent = chunk.startswith("*")
        nums = chunk.lstrip("*").split()
        if len(nums) % 2:
            return None
        try:
            pts = [(float(nums[k]), float(nums[k + 1])) for k in range(0, len(nums), 2)]
        except ValueError:
            return None
        out.append((accent, pts))
    return out


def extra_squadron(tables: dict[str, list[dict]], report: Report) -> None:
    """E8. 부대 엠블럼·팀 색·시안 부대 (D-35) — 능력치 열 금지(P8), 조각 종류, 도형 형식, 색 형식, 참조, 태그 형식."""
    emblem, teams, squads = tables.get("DT_Emblem", []), tables.get("DT_Team", []), tables.get("DT_Squadron", [])
    for name, rows in (("DT_Emblem", emblem), ("DT_Team", teams), ("DT_Squadron", squads)):
        if rows:
            bad = set(rows[0].keys()) & PILOT_FORBIDDEN_COLUMNS
            if bad:
                report.fail("E8", f"{name}: 능력치·가격 열 {sorted(bad)} — 부대·엠블럼은 외형 전용 (P8)")
    kinds: dict[str, str] = {}
    for i, row in enumerate(emblem, start=2):
        pid, kind = row.get("Id", ""), row.get("Kind", "")
        kinds[pid] = kind
        if kind not in EMBLEM_KINDS:
            report.fail("E8", f"DT_Emblem:{i}: {pid} Kind='{kind}' 는 Frame·Symbol·Color 가 아님")
            continue
        if kind == "Color":
            if not re.fullmatch(r"[0-9A-Fa-f]{6}", row.get("Color", "")):
                report.fail("E8", f"DT_Emblem:{i}: {pid} Color='{row.get('Color')}' 는 RRGGBB 가 아님")
            continue
        polys = _polygons(row.get("Shape", ""))
        if not polys:
            report.fail("E8", f"DT_Emblem:{i}: {pid} Shape 형식 오류 (x y 쌍, 다각형은 ' / ', 장식은 '*')")
            continue
        for accent, pts in polys:
            if len(pts) < 3:
                report.fail("E8", f"DT_Emblem:{i}: {pid} 다각형 꼭짓점 {len(pts)}개 (3개 이상)")
            if any(not (0 <= x <= 100 and 0 <= y <= 100) for x, y in pts):
                report.fail("E8", f"DT_Emblem:{i}: {pid} 좌표가 0~100 칸 밖")
            if kind == "Frame" and accent:
                report.fail("E8", f"DT_Emblem:{i}: {pid} 틀에는 장식(*) 다각형을 쓰지 않음")
        if kind == "Frame":
            scale = to_float(row.get("SymbolScale", ""))
            if scale is None or not (0.3 <= scale <= 1.0):
                report.fail("E8", f"DT_Emblem:{i}: {pid} SymbolScale='{row.get('SymbolScale')}' 는 0.3~1.0")
    for need in EMBLEM_KINDS:
        if emblem and need not in kinds.values():
            report.fail("E8", f"DT_Emblem: Kind={need} 행이 하나도 없음")
    if not (2 <= len(teams) <= TEAM_MAX):
        report.fail("E8", f"DT_Team: 팀 {len(teams)}개 (2~{TEAM_MAX})")
    colors = [r.get("Color", "").upper() for r in teams]
    for i, row in enumerate(teams, start=2):
        if not re.fullmatch(r"[0-9A-Fa-f]{6}", row.get("Color", "")):
            report.fail("E8", f"DT_Team:{i}: {row.get('Id')} Color 형식 오류")
        if not re.fullmatch(r"[A-Z0-9]{1,8}", row.get("Label", "")):
            report.fail("E8", f"DT_Team:{i}: {row.get('Id')} Label='{row.get('Label')}' 는 영문 대문자·숫자 (이름표 기본 폰트에 한글 없음)")
    if len(set(colors)) != len(colors):
        report.fail("E8", "DT_Team: 팀 색이 겹침")
    tags: set[str] = set()
    for i, row in enumerate(squads, start=2):
        sid, tag = row.get("Id", ""), row.get("Tag", "")
        if not re.fullmatch(r"[A-Z0-9]{2,5}", tag):
            report.fail("E8", f"DT_Squadron:{i}: {sid} Tag='{tag}' 는 영문 대문자·숫자 2~5자")
        if tag in tags:
            report.fail("E8", f"DT_Squadron:{i}: {sid} Tag='{tag}' 중복")
        tags.add(tag)
        for col, want in (("Frame", "Frame"), ("Symbol", "Symbol"), ("FieldColor", "Color"),
                          ("SymbolColor", "Color"), ("RimColor", "Color")):
            if kinds.get(row.get(col, "")) != want:
                report.fail("E8", f"DT_Squadron:{i}: {sid} {col}='{row.get(col)}' 가 DT_Emblem {want} 가 아님")
        if row.get("FieldColor") == row.get("SymbolColor"):
            report.fail("E8", f"DT_Squadron:{i}: {sid} 바탕색과 문양색이 같음 (문양이 안 보임)")
        if not [m for m in row.get("Members", "").split(";") if m.strip()]:
            report.fail("E8", f"DT_Squadron:{i}: {sid} Members 가 비어 있음 (첫 번째가 부대장)")
    report.finish("E8")


def extra_paint(tables: dict[str, list[dict]], report: Report) -> None:
    """E9. 기체 도장 (D-38) — 능력치·가격 열 금지(P8), 첫 행은 Color 빈 기본 도장, 색 형식, 색 중복, 팀 색과 같은 색 금지."""
    rows = tables.get("DT_Paint", [])
    if rows:
        bad = set(rows[0].keys()) & PILOT_FORBIDDEN_COLUMNS
        if bad:
            report.fail("E9", f"DT_Paint: 능력치·가격 열 {sorted(bad)} — 도장은 외형 전용 (P8)")
        if rows[0].get("Color", ""):
            report.fail("E9", f"DT_Paint:2: 첫 행({rows[0].get('Id')})은 Color 가 빈 기본 도장이어야 함")
    else:
        report.fail("E9", "DT_Paint: 행이 없음")
    teams = {r.get("Color", "").upper() for r in tables.get("DT_Team", [])}
    seen: set[str] = set()
    for i, row in enumerate(rows, start=2):
        pid, col = row.get("Id", ""), row.get("Color", "")
        if i > 2 and not re.fullmatch(r"[0-9A-Fa-f]{6}", col):
            report.fail("E9", f"DT_Paint:{i}: {pid} Color='{col}' 는 RRGGBB 가 아님")
            continue
        if col.upper() in seen:
            report.fail("E9", f"DT_Paint:{i}: {pid} Color 중복")
        if col and col.upper() in teams:
            report.fail("E9", f"DT_Paint:{i}: {pid} 팀 색과 같은 도장 — 팀전에서 구분이 안 됨")
        seen.add(col.upper())
        lv = to_int(row.get("UnlockLevel", "0"))
        if lv is None or lv < 0:
            report.fail("E9", f"DT_Paint:{i}: {pid} UnlockLevel 은 0 이상 정수")
    report.finish("E9")


def extra_scenario(tables: dict[str, list[dict]], report: Report) -> None:
    """E10. 시나리오 (D-42) — 막·순서 중복, 목표, 맵·기체·도장·팀·등장인물 참조, 대사 참조·트리거, 미션마다 브리핑."""
    missions = tables.get("DT_Scenario", [])
    cast = {r.get("Id", "") for r in tables.get("DT_ScenarioCast", [])}
    lines = tables.get("DT_ScenarioLine", [])
    maps = {r.get("MapId", "") for r in tables.get("DT_MapLayout", [])}
    aircraft = {r.get("Id", "") for r in tables.get("DT_Aircraft", [])}
    paints = {r.get("Id", "") for r in tables.get("DT_Paint", [])}
    squads = {r.get("Id", "") for r in tables.get("DT_Squadron", [])}
    pilots = {r.get("Id", "") for r in tables.get("DT_Pilot", [])}
    roles = {r.get("Id", "") for r in tables.get("DT_TeamRole", [])}
    teams = len(tables.get("DT_Team", []))
    if not missions:
        report.fail("E10", "DT_Scenario: 행이 없음")
    seen: set[tuple[str, str]] = set()
    ids = set()
    for i, row in enumerate(missions, start=2):
        mid = row.get("Id", "")
        ids.add(mid)
        key = (row.get("Act", ""), row.get("Order", ""))
        if key in seen:
            report.fail("E10", f"DT_Scenario:{i}: {mid} 막·순서 {key} 중복")
        seen.add(key)
        obj = row.get("Objective", "")
        if obj not in SCENARIO_OBJECTIVES:
            report.fail("E10", f"DT_Scenario:{i}: {mid} Objective '{obj}' 모름")
        if row.get("MapId", "") not in maps:
            report.fail("E10", f"DT_Scenario:{i}: {mid} MapId '{row.get('MapId')}' 가 DT_MapLayout 에 없음")
        for col in ("AllyTeam", "EnemyTeam"):
            t = to_int(row.get(col, ""))
            if t is None or not (0 <= t < teams):
                report.fail("E10", f"DT_Scenario:{i}: {mid} {col}={row.get(col)} 가 DT_Team 범위(0~{teams - 1}) 밖")
        if row.get("AllyTeam") == row.get("EnemyTeam"):
            report.fail("E10", f"DT_Scenario:{i}: {mid} 아군·적 팀이 같음")
        timed = obj in ("Survive", "Defend")
        if timed and (to_float(row.get("SurviveSec", "")) or 0) <= 0:
            report.fail("E10", f"DT_Scenario:{i}: {mid} 생존·방어인데 SurviveSec 없음")
        if not timed and (to_float(row.get("TimeLimitSec", "")) or 0) <= 0:
            report.fail("E10", f"DT_Scenario:{i}: {mid} TimeLimitSec 없음 (끝나지 않는 미션)")
        for col in ("Wingmen", "EnemyCast"):
            for c in [x.strip() for x in row.get(col, "").split(";") if x.strip()]:
                if c not in cast:
                    report.fail("E10", f"DT_Scenario:{i}: {mid} {col} '{c}' 가 DT_ScenarioCast 에 없음")
        if obj == "Boss" and row.get("BossCast", "") not in cast:
            report.fail("E10", f"DT_Scenario:{i}: {mid} BossCast '{row.get('BossCast')}' 없음")
        for a in [x.strip() for x in row.get("EnemyAircraft", "").split(";") if x.strip()] + [row.get("BossAircraft", "")]:
            if a and a not in aircraft:
                report.fail("E10", f"DT_Scenario:{i}: {mid} 기체 '{a}' 가 DT_Aircraft 에 없음")
        if row.get("EnemyPaint", "") and row["EnemyPaint"] not in paints:
            report.fail("E10", f"DT_Scenario:{i}: {mid} EnemyPaint '{row['EnemyPaint']}' 없음")
        if not row.get("EnemyName", "").isascii():
            report.fail("E10", f"DT_Scenario:{i}: {mid} EnemyName 은 ASCII (이름표 폰트에 한글 없음)")
    for i, row in enumerate(tables.get("DT_ScenarioCast", []), start=2):
        cid = row.get("Id", "")
        if row.get("Color", "") and not re.fullmatch(r"[0-9A-Fa-f]{6}", row["Color"]):
            report.fail("E10", f"DT_ScenarioCast:{i}: {cid} Color 는 RRGGBB")
        if row.get("PilotId", "") and row["PilotId"] not in pilots:
            report.fail("E10", f"DT_ScenarioCast:{i}: {cid} PilotId '{row['PilotId']}' 가 DT_Pilot 에 없음")
        if row.get("Squadron", "") and row["Squadron"] not in squads:
            report.fail("E10", f"DT_ScenarioCast:{i}: {cid} Squadron '{row['Squadron']}' 가 DT_Squadron 에 없음")
        if row.get("Role", "") and row["Role"] not in roles:
            report.fail("E10", f"DT_ScenarioCast:{i}: {cid} Role '{row['Role']}' 가 DT_TeamRole 에 없음")
        if row.get("Aircraft", "") and row["Aircraft"] not in aircraft:
            report.fail("E10", f"DT_ScenarioCast:{i}: {cid} Aircraft '{row['Aircraft']}' 가 DT_Aircraft 에 없음")
    for i, row in enumerate(missions, start=2):
        if not row.get("Rank", "").strip() and not row.get("Medal", "").strip():
            report.fail("E10", f"DT_Scenario:{i}: {row.get('Id')} 진급(Rank)·훈장(Medal) 둘 다 비어 있음")
        art = row.get("LoadingArt", "").strip().upper()   # 시즌 전환 로딩 그림 (D-59) — 타이틀 시안 텍스처 이름
        if art and art not in ("BATTLE", "DAWN", "SPACE"):
            report.fail("E10", f"DT_Scenario:{i}: {row.get('Id')} LoadingArt '{art}' 모름 (BATTLE·DAWN·SPACE)")
    # D-44 소속 부대 — 2행, 엠블럼 참조, ASCII. 문구의 부대 이름은 토큰으로만
    factions = tables.get("DT_ScenarioFaction", [])
    if len(factions) != 2:
        report.fail("E10", f"DT_ScenarioFaction: 2행(우리·라이벌)이어야 함 — {len(factions)}행")
    for i, row in enumerate(factions, start=2):
        if row.get("Squadron", "") not in squads:
            report.fail("E10", f"DT_ScenarioFaction:{i}: {row.get('Id')} Squadron '{row.get('Squadron')}' 가 DT_Squadron 에 없음")
        if not (row.get("Unit", "").isascii() and row.get("Callsign", "").isascii()):
            report.fail("E10", f"DT_ScenarioFaction:{i}: {row.get('Id')} Unit·Callsign 은 ASCII")
    cast_factions = {"ALLY", "RIVAL", "ALLY_HQ", "RIVAL_HQ", "SERAK", "NONE"}
    tokens = {"{PLAYER}", "{ALLY}", "{RIVAL}", "{ALLY_CS}", "{RIVAL_CS}", "{ALLY_NATION}", "{RIVAL_NATION}", "{ALLY_BIRD}", "{RIVAL_BIRD}"}
    for i, row in enumerate(tables.get("DT_ScenarioCast", []), start=2):
        if row.get("Faction", "") not in cast_factions:
            report.fail("E10", f"DT_ScenarioCast:{i}: {row.get('Id')} Faction '{row.get('Faction')}' 모름 ({', '.join(sorted(cast_factions))})")
        if row.get("Faction") in ("ALLY", "RIVAL") and row.get("Squadron", ""):
            report.fail("E10", f"DT_ScenarioCast:{i}: {row.get('Id')} ALLY·RIVAL 인물의 Squadron 은 비움 (DT_ScenarioFaction 이 정함)")
    def check_text(where, text):
        if "HAWK" in text or "EAGLE" in text:
            report.fail("E10", f"{where}: 부대 이름을 직접 씀 — {{ALLY}}·{{RIVAL}} 토큰을 쓰십시오 (D-44)")
        for t in re.findall(r"\{[A-Z_]+\}", text):
            if t not in tokens:
                report.fail("E10", f"{where}: 모르는 토큰 {t}")
    for i, row in enumerate(lines, start=2):
        check_text(f"DT_ScenarioLine:{i}: {row.get('Id')}", row.get("Text", ""))
    for i, row in enumerate(tables.get("DT_ScenarioCast", []), start=2):
        check_text(f"DT_ScenarioCast:{i}: {row.get('Id')} Title", row.get("Title", ""))
    for i, row in enumerate(missions, start=2):
        for col in ("Summary", "Title", "ActTitle", "EnemyName"):
            check_text(f"DT_Scenario:{i}: {row.get('Id')} {col}", row.get(col, ""))

    briefed = set()
    for i, row in enumerate(lines, start=2):
        lid = row.get("Id", "")
        if row.get("MissionId", "") not in ids:
            report.fail("E10", f"DT_ScenarioLine:{i}: {lid} MissionId '{row.get('MissionId')}' 없음")
        if row.get("Trigger", "") not in SCENARIO_TRIGGERS:
            report.fail("E10", f"DT_ScenarioLine:{i}: {lid} Trigger '{row.get('Trigger')}' 모름")
        if row.get("Speaker", "") not in cast:
            report.fail("E10", f"DT_ScenarioLine:{i}: {lid} Speaker '{row.get('Speaker')}' 없음")
        if not row.get("Text", "").strip():
            report.fail("E10", f"DT_ScenarioLine:{i}: {lid} 빈 대사")
        if row.get("Trigger") == "Briefing":
            briefed.add(row.get("MissionId", ""))
    for mid in sorted(ids - briefed):
        report.fail("E10", f"DT_Scenario: {mid} 브리핑 대사 없음")
    report.finish("E10")


def extra_numeric_sanity(tables: dict[str, list[dict]], report: Report) -> None:
    """E3. 음수가 들어오면 안 되는 열에 음수가 있는가.

    Damage와 Ammo는 예외입니다. Damage 음수 = 회복(§17.4 규약),
    Ammo -1 = 무한.
    """
    non_negative = [
        ("DT_Item", ("Cooldown", "Range", "ProjectileSpeed", "Duration", "Radius",
                     "ShopPrice", "WarnBeforeFire")),
        ("DT_Aircraft", ("BaseHP", "BoostDuration", "BoostCooldown", "ExtraItemSlots",
                         "UnlockLevel", "StorePrice_Same", "StorePrice_Upgrade")),
        ("DT_Enemy", ("HP", "Damage", "FireRate", "DetectRange", "AggroTime",
                      "SpawnFromKm", "CreditReward")),
        ("DT_Poi", ("DockSpeedLimit", "DockTimeSec", "BaseRepairCost",
                    "RepairCostMultiplier", "BoostRefillCost", "AmmoRefillCost")),
    ]
    for table, cols in non_negative:
        for i, row in enumerate(tables.get(table, []), start=2):
            for col in cols:
                v = to_float(row.get(col, ""))
                if v is not None and v < 0:
                    report.fail("E3", f"{table}:{i}: {row.get('Id')} {col}={v} 가 음수")

    for i, row in enumerate(tables.get("DT_Item", []), start=2):
        ammo = to_int(row.get("Ammo", ""))
        if ammo is not None and ammo < -1:
            report.fail("E3", f"DT_Item:{i}: {row.get('Id')} Ammo={ammo} (무한은 -1)")
    report.finish("E3")


def main() -> int:
    parser = argparse.ArgumentParser(description="FPG 밸런스 데이터 검증")
    parser.add_argument("--dir", type=Path, default=None, help="CSV 폴더 (기본: Config/DataTables)")
    args = parser.parse_args()

    root = Path(__file__).resolve().parent.parent
    data_dir = args.dir or (root / "Config" / "DataTables")

    if not data_dir.is_dir():
        print(f"[오류] 데이터 폴더를 찾을 수 없습니다: {data_dir}", file=sys.stderr)
        return 1

    report = Report()

    tables: dict[str, list[dict]] = {}
    for name in EXPECTED_TABLES:
        path = data_dir / f"{name}.csv"
        if not path.is_file():
            report.fail("T0", f"{name}.csv 가 없습니다 ({data_dir})")
            tables[name] = []
            continue
        tables[name] = load_csv(path, report)
    report.finish("T0")
    report.finish("F1")
    report.finish("C1")

    for rule in (
        rule_v1_unique_ids, rule_v2_stat_sum, rule_v5_supported_modes,
        rule_v6_drop_rate, rule_v8_unlock_level, rule_v9_speed_order,
        rule_v10_mode_mask, extra_enums, extra_level_curve, extra_flight_keys,
        extra_health_keys, extra_numeric_sanity, extra_pilots, extra_squadron, extra_paint, extra_scenario,
    ):
        rule(tables, report)

    # 엔진·에셋이 있어야 하는 규칙은 건너뛴 사실을 명시적으로 남깁니다.
    report.skip("V3", "EffectClass/AbilityClass/BehaviorTree — Content/ 필요 (M2)")
    report.skip("V4", "MeshPath/IconPath/PreviewPath — 에셋 필요 (M2)")
    report.skip("V7", "NameKey 4개 언어 — Localization/ 필요 (M2)")

    # ── 출력 ──
    print(f"FPG 데이터 검증 — {data_dir}")
    print(f"표 {len([t for t in tables.values() if t])}/{len(EXPECTED_TABLES)}종 로드\n")

    for rule in sorted(set(report.passed)):
        print(f"  [통과] {rule}")
    for rule, reason in report.skipped:
        print(f"  [보류] {rule} — {reason}")

    if report.failures:
        print(f"\n실패 {len(report.failures)}건:")
        for rule, message in report.failures:
            print(f"  [{rule}] {message}")
        print("\n검증 실패 — 빌드를 통과시키지 않습니다.")
        return 1

    print("\n전 규칙 통과.")
    return 0


if __name__ == "__main__":
    sys.exit(main())
