# docs/20 시나리오 대본 생성기 — 대사는 DT_ScenarioLine.csv 그대로, 지문만 이 파일에 씀 (D-43).
# 사용: py Tools/gen_scenario_screenplay.py . docs/20_scenario_screenplay.md
import csv, sys, pathlib
root = pathlib.Path(sys.argv[1])
dt = root / "Config" / "DataTables"
missions = list(csv.DictReader(open(dt / "DT_Scenario.csv", encoding="utf-8")))
cast = {r["Id"]: r for r in csv.DictReader(open(dt / "DT_ScenarioCast.csv", encoding="utf-8"))}
lines = list(csv.DictReader(open(dt / "DT_ScenarioLine.csv", encoding="utf-8")))
missions.sort(key=lambda r: (int(r["Act"]), int(r["Order"])))
# D-44 — 문구의 부대 토큰은 기본 선택(HAWKS = 우리, EAGLES = 라이벌)으로 풀어서 씀
fac = {r["Id"]: r for r in csv.DictReader(open(dt / "DT_ScenarioFaction.csv", encoding="utf-8"))}
def fx(t, ally="HAWKS", rival="EAGLES"):
    for pre, row in (("ALLY", fac[ally]), ("RIVAL", fac[rival])):
        t = (t.replace("{%s_NATION}" % pre, row["Nation"]).replace("{%s_BIRD}" % pre, row["Bird"])
              .replace("{%s_CS}" % pre, row["Callsign"]).replace("{%s}" % pre, row["Unit"]))
    return t
for r in lines: r["Text"] = fx(r["Text"])
for r in cast.values(): r["Title"] = fx(r["Title"])
for r in missions:
    for c in ("Summary", "Title", "ActTitle"): r[c] = fx(r[c])

def who(cid):
    if cid == "CAST_PLAYER": return "잭"
    if cid == "CAST_JANE": return "제인"
    if cid == "CAST_NARRATOR": return "해설"
    return cast[cid]["Callsign"] or cast[cid]["Name"]

COND = {"Start": "미션 시작", "Wave2": "두 번째 파상", "Wave3": "세 번째 파상", "Boss": "에이스 등장",
        "Half": "목표 절반", "Danger": "거점 체력 절반", "Ally": "아군 첫 격추"}
MAPK = {"MAP_SEOUL": "서울", "MAP_LONDON": "런던", "MAP_NEW_YORK": "뉴욕", "MAP_SHANGHAI": "상하이",
        "MAP_KENYA": "케냐", "MAP_SPACE": "우주"}

# 미션별 지문: (브리핑 머리, 브리핑 지문, 도입 머리, 도입 지문, 교전 지문, 엔딩 머리, 엔딩 지문)
S = {
"SC_A1_M1": ("HAWKS 기지 격납고 — 새벽",
  "빈 격납고. 벽에 걸린 낡은 비행복 사진 한 장 — 잭의 아버지다. 그 앞에 막 지급받은 헬멧을 든 잭이 서 있다. 어깨가 넓고 등이 곧다. 문 쪽에서 비행복 차림의 제인이 걸어 들어온다.",
  "활주로 — 해 뜰 무렵",
  "훈련기 두 대가 나란히 선다. 2군 정비 담당 PATCH 가 점검표를 들고 잭의 기체 아래를 한 바퀴 돈다.",
  "서울 상공에 훈련용 링이 줄지어 떠 있다. 제인의 기체가 앞서 나가고, 잭이 그 날개 끝을 따라간다.",
  "활주로 — 아침",
  "착륙한 잭이 헬멧을 벗는다. 땀에 젖은 얼굴에 웃음이 번진다. BELL 중장이 계급장을 들고 다가온다."),
"SC_A1_M2": ("2군 대기실 — 새벽",
  "좁은 대기실. 2군 다섯이 앉아 있다. 벽 화면에 서울 공역 지도와 북쪽 경계선을 넘은 점 열 개. BELL 이 화면 앞에 선다.",
  "서울 상공 — 해 뜰 무렵",
  "2군 편대가 구름층을 뚫고 올라온다. CUT TO — 북쪽 경계선 너머, 검붉은 독수리 엠블럼의 EAGLES 1군 네 기가 느리게 선회한다.",
  "흰 도장의 무인 정찰기 편대가 저공으로 파고든다.",
  "서울 북쪽 경계선 — 아침",
  "경계선 너머 EAGLES 네 기가 교전 거리 바로 밖에서 원을 그린다. 선두기 RAVEN 의 날개가 한 번 기울어진다 — 인사인지, 도발인지."),
"SC_A1_M3": ("1군 브리핑실 — 오전",
  "처음 들어와 보는 1군 브리핑실. 의자가 좋다. 잭은 맨 뒷줄에 앉는다. 앞줄의 DUKE 가 돌아보며 껌을 씹는다. 제인은 잭을 보고 작게 고개를 끄덕인다.",
  "런던 상공 — 안개",
  "템스강 위로 안개가 깔렸다. 동맹 레이더 기지의 탐지 범위가 보이지 않는 그물처럼 펼쳐져 있다.",
  "침투 표시가 하나씩 켜진다. 제인이 길을 보고, DUKE 가 앞을 뚫고, 잭이 뒤를 받친다.",
  "런던 상공 — 귀환 중",
  "임무를 마친 편대가 기수를 돌린다. 그 순간 구름 속에서 EAGLES 요격기 한 대가 튀어나온다."),
"SC_A1_M4": ("2군 대기실 — 밤",
  "불 꺼진 대기실. BELL 이 혼자 서 있다. 사령부의 '불승인' 도장이 찍힌 서류가 탁자 위에 놓여 있다. 잭이 비행복 지퍼를 끝까지 올린다.",
  "케냐 고원 상공 — 해 질 녘",
  "붉은 고원 위로 2군 네 기가 저공으로 날아간다. 멀리 철조망과 탐조등이 보이는 포로 수용 기지.",
  "링이 기지 쪽으로 이어진다. 뒤에서 구출 헬기가 잭의 항적을 그대로 따라온다.",
  "포로 수용 기지 — 밤",
  "구출 헬기가 이륙한다. 담요를 두른 제인이 헬기 문가에서 잭의 기체를 올려다본다. 기지로 돌아온 활주로에서 IRONSIDE 가 기다리고 있다."),
"SC_A1_M5": ("1군 브리핑실 — 오후",
  "이제 잭의 자리는 앞줄이다. DUKE 의 이름표가 붙어 있던 자리. IRONSIDE 가 RAVEN 의 결투 신청 전문을 화면에 띄운다.",
  "상하이 상공 — 해 질 녘",
  "양측 지원기가 물러나고, 텅 빈 하늘에 두 기만 남는다. 잭의 매, RAVEN 의 독수리.",
  "두 기가 정면으로 스친다. 결투 도중 고고도에 정체불명의 반응이 점점 늘어난다.",
  "상하이 상공 — 해 질 녘",
  "RAVEN 의 낙하산이 펼쳐진다. 그 위로, 구름이 갈라진다."),
"SC_A2_M1": ("연합 임시 지휘소 — 낮",
  "급조한 지휘소. 화면마다 불타는 도시. BELL 의 목소리가 쉬어 있다. 잭과 제인, VEGA 가 지도 앞에 선다.",
  "상하이 상공 — 연기",
  "고층 빌딩 사이로 세라크 전투기가 날아다닌다. 대피로를 따라 수송기가 줄지어 뜬다.",
  "끝없이 몰려오는 세라크 편대. 셀 수 있는 건 시간뿐이다.",
  "상하이 외곽 비행장 — 저녁",
  "HAWKS 와 EAGLES 의 기체가 한 활주로에 나란히 선다. IRONSIDE 와 GRIMM 이 처음으로 악수한다."),
"SC_A2_M2": ("합동 격납고 — 새벽",
  "매와 독수리 엠블럼이 섞여 정비를 받는다. 출격 직전, 제인이 잭의 기체 사다리 아래에서 그를 붙잡는다.",
  "뉴욕 상공 — 아침",
  "자유의 여신상 너머로 세라크 전진 기지의 보라색 불빛. 합동 편대가 처음으로 한 대형을 짠다.",
  "세라크 편대가 파상으로 밀려온다.",
  "뉴욕 상공 — 노을",
  "전진 기지가 무너지고, 편대가 귀환 대형을 짠다. 무전 너머 제인의 숨소리가 들린다."),
"SC_A2_M3": ("2군 대기실 — 오전",
  "잭이 다시 2군 대기실에 선다. 이번엔 지휘관으로. MISTRAL 이 웃고, PATCH 가 정비 장갑을 벗는다.",
  "런던 그리니치 상공",
  "연합 사령부 위로 방어 링이 빛난다. 세라크 돌격기가 수평선 너머에서 몰려온다.",
  "돌격기들은 싸우지 않는다. 거점으로 곧장 돌진한다.",
  "그리니치 사령부 — 해 질 녘",
  "방벽이 버텼다. 2군 다섯 기가 사령부 위를 낮게 지나간다. 무전으로 IRONSIDE 의 목소리가 들어온다."),
"SC_A2_M4": ("궤도 진입선 — 출격 직전",
  "우주 진입용 부스터를 단 기체들. IRONSIDE 가 잭의 어깨를 두드린다. 처음 보는 웃음이다.",
  "지구 궤도",
  "푸른 지구를 등지고, 거대한 세라크 기함이 떠 있다. 소행성 잔해 사이로 호위 편대가 펼쳐진다.",
  "기함 앞, 총사령관의 기체가 직접 나선다.",
  "지구 궤도 — 기함 잔해",
  "총사령관 기체가 불타며 흩어진다. 잔해 속에서 마지막 통신이 열린다."),
"SC_A3_M1": ("노획한 도약문 앞 — 궤도",
  "기함 잔해에서 뜯어낸 도약문이 보랏빛으로 맥동한다. 잭의 기체 꼬리에 부대장 표식이 새로 칠해져 있다.",
  "도약문 입구",
  "매와 독수리가 한 줄로 늘어선다. 문이 열린다.",
  "회랑 벽이 일렁인다. 링 하나를 놓치면 회랑이 무너진다.",
  "세라크 본성 궤도",
  "회랑을 빠져나오자 보라색 하늘 아래 낯선 행성이 펼쳐진다."),
"SC_A3_M2": ("본성 궤도 — 대형 정비 중",
  "제인이 센티널 화면으로 방공망을 훑는다. 세 겹의 고리가 행성을 감싸고 있다.",
  "본성 궤도 — 방공망 앞",
  "BLAZE 가 선두로 튀어 나간다. ANVIL 이 한숨을 쉬고 따라간다.",
  "방공망이 한 겹씩 벗겨진다.",
  "본성 궤도 — 잠깐의 정적",
  "방공망이 무너졌다. 제인의 기체가 잭의 기체 옆으로 붙는다. 캐노피 너머로 서로가 보인다."),
"SC_A3_M3": ("본성 궤도 — 작전 직전",
  "본진을 감싼 거대한 방벽. 그 앞을 지키는 기함 KEEPER. 제인이 먼저 출격 준비를 한다. 잭은 그녀를 말리지 못한다.",
  "방벽 앞",
  "제인의 기체가 홀로 방벽 쪽으로 사라진다. 잠시 뒤, 방벽 위에 빨간 표적 좌표가 찍힌다.",
  "KEEPER 와 친위대. 그리고 어느 순간, 무전 너머 제인의 목소리가 떨린다.",
  "방벽 잔해 — 정적",
  "기함이 무너지며 방벽이 걷힌다. 잭이 제인이 있던 좌표를 몇 번이고 다시 지나간다. 아무것도 없다."),
"SC_A3_M4": ("본성 궤도 — 마지막 출격 직전",
  "잭의 기체 아래에 초대형 폭탄이 매달린다. 정비하던 PATCH 가 손을 멈추고, 아무 말 없이 기체에 손을 얹는다.",
  "본성 궤도 — 장례",
  "편대가 원을 그리며 멈춘다. 잭이 캐노피를 열고, 제인의 헬멧을 별들 사이로 놓아 보낸다. 헬멧이 천천히 멀어진다.",
  "심장부로 이어지는 링 네 개. 그 끝에 박동하는 코어.",
  "도약문 — 귀환",
  "섬광. 편대가 무너지는 하늘을 뚫고 도약문으로 돌아온다. 대형 한가운데가 비어 있다. FADE TO — 지구, 수많은 도시의 하늘."),
}
# 특정 대사 앞에 넣는 지문
D = {
"L_A1M1_03": "제인이 잭을 위아래로 훑어본다.",
"L_A1M1_13": "마지막 링을 통과한 잭의 기체가 제인 옆으로 나란히 붙는다.",
"L_A1M2_15": "경계선 쪽 레이더에 새 점 넷이 뜬다.",
"L_A1M3_14": "제인의 기체에서 검은 연기가 쏟아진다. 잭이 기수를 돌리지만 이미 멀다.",
"L_A1M3_16": "CUT TO — 동맹 무전망.",
"L_A1M3_17": "기지. DUKE 가 들것에 실려 나간다. 제인의 자리는 비어 있다.",
"L_A1M4_02": "잭이 한 걸음 앞으로 나선다.",
"L_A1M4_18": "IRONSIDE 가 잭의 가슴에 훈장을 단다. 표정은 엄하지만, 눈은 웃고 있다.",
"L_A1M5_09": "레이더 화면 위쪽 끝에 점이 하나, 둘, 수십 개로 번진다.",
"L_A1M5_14": "착륙한 잭에게 IRONSIDE 가 1군 에이스 휘장을 건넨다.",
"L_A1M5_16": "도시 위로 거대한 그림자가 드리운다. 사이렌.",
"L_A2M1_06": "옆 공역에서 독수리 엠블럼 한 기가 잭 쪽으로 미끄러져 들어온다.",
"L_A2M1_15": "활주로. 두 부대장이 마주 선다.",
"L_A2M2_15": "귀환 대형. 제인이 무전 채널을 1:1 로 바꾼다.",
"L_A2M3_15": "BELL 이 잭의 어깨에 소령 계급장을 단 직후, 무전기가 울린다.",
"L_A2M4_15": "잔해 속 기함 포탑 하나가 마지막으로 빛난다. 잭을 향해. IRONSIDE 의 기체가 그 사이로 뛰어든다.",
"L_A2M4_18": "IRONSIDE 의 기체 신호가 깜박이다 꺼진다.",
"L_A3M1_04": "잭이 부대장 표식을 손가락으로 쓸어 본다.",
"L_A3M2_12": "제인이 캐노피 너머로 잭을 본다.",
"L_A3M3_10": "제인의 기체가 보라색 광선에 붙들려 기함 쪽으로 끌려간다.",
"L_A3M3_12": "잭의 기체가 반쯤 기수를 돌린다. RAVEN 이 그 앞을 가로막는다.",
"L_A3M3_13": "제인의 목소리가 이상하게 차분하다.",
"L_A3M3_14": "잭의 무전에 잡음만 남는다. 잭이 이를 악물고 기수를 다시 기함으로 돌린다.",
"L_A3M3_20": "잭이 헬멧 안에서 눈을 감는다.",
"L_A3M4_12": "코어가 시야를 가득 채운다. 잭이 방아쇠 덮개를 연다.",
"L_A3M4_14": "잭이 헬멧을 벗는다. 조종석 계기판에 끼워 둔 사진 두 장 — 아버지, 그리고 제인.",
"L_A3M4_19": "서울, 런던, 뉴욕, 상하이. 광장마다 사람들이 하늘을 올려다본다.",
"L_A3M4_20": "FADE TO BLACK. 아주 멀리서 무언가 깜박인다.",
}

out = []
w = out.append
w("# 20. 시나리오 대본 — 영화 시나리오 형식 (D-42 · D-43 개편)")
w("")
w("> 주인공 **잭**의 이야기로 다시 쓴 시나리오 모드 Season 3 · 13 Episodes 의 대본입니다 (2026-12-07 사용자 구상 → D-43, Season·Episode 표기 D-47).")
w("> 미션 구성·규칙은 [19 시나리오 모드](19_scenario_mode.md), 결정은 [14 D-42 · D-43](14_open_questions.md).")
w("")
w("## 0. 이 문서를 읽는 법")
w("")
w("| 표기 | 뜻 |\n|---|---|")
w("| `S#1-1-1.` | 씬 번호 — Season·Episode·장면 순 (Season 1, Episode 1 의 1장면) |")
w("| **지문** (인용 블록) | 화면에 보이는 것 · 분위기. 지금 게임 컷신은 **글자만**(레터박스 + 화자 + 대사)이라, 지문은 앞으로 카메라·아트 연출의 기준입니다 |")
w("| `인물 (무전)` | 조종석·관제 무전. 게임에서는 화면 아래 무전 자막 |")
w("| `해설 (V.O.)` | 화면 밖 목소리 |")
w("| `[조건: …]` | 미션 중 대사가 나오는 때 (데이터 Trigger `Start · Wave2 · Wave3 · Boss · Half · Danger · Ally`) |")
w("| `── 성공 시 ──` / `── 실패 시 ──` | 결과 분기. 실패하면 결과 화면으로 가고 엔딩 장면(Outro)은 나오지 않습니다 |")
w("| `자막:` | 화면 가운데 큰 글씨 (Season 제목) |")
w("| 부대 이름 | 이 대본은 **HAWKS 를 고른 경우**로 씁니다. 시나리오 첫 화면에서 EAGLES 를 고르면 HAWKS↔EAGLES, 매↔독수리, 자유 연합↔북방 동맹이 서로 바뀝니다 (D-44, 인물·이야기는 그대로) |")
w("| 🎖 | 이 미션을 깨면 잭이 받는 진급·훈장 (`DT_Scenario` `Rank` · `Medal`) |")
w("")
w(f"⚠️ **대사의 원본은 `Config/DataTables/DT_ScenarioLine.csv` 입니다.** 이 문서는 그 CSV {len(lines)}줄을 그대로 옮겨 만들었습니다. 대사를 고칠 때는 CSV 를 고친 뒤 `py Tools/gen_scenario_screenplay.py . docs/20_scenario_screenplay.md` 로 이 문서를 다시 만드세요 (지문은 그 스크립트 안에 있음).")
w("")
w("---")
w("")
w("## 1. 로그라인")
w("")
w("> 전쟁에서 조종사 아버지를 잃은 스물다섯 살 청년 잭은, 가족의 반대를 뒤로하고 HAWKS 2군 말단으로 자원한다. 교관 제인에게 비행을 배우고, 포로가 된 그녀를 구해 내고, 1군 에이스가 된다. 외계 세라크가 하늘을 가르자 원수 EAGLES 와 손을 잡고, 쓰러진 부대장의 유언으로 부대를 이끈다. 마지막 비행에서 그는 사랑하는 사람을 잃고, 적의 심장에 폭탄을 꽂고 돌아오지 않는다 — 그리고 세계가 그의 이름을 부른다.")
w("")
w("## 2. 등장인물")
w("")
w("### 주인공")
w("")
w("| 인물 | 한 줄 묘사 |\n|---|---|")
w("| **잭** (LANCER) | 미국인 남성, 25세. 넓은 어깨와 곧은 등 — 정의감과 체격을 함께 갖춘 군인. 아버지는 전쟁에서 전사한 전투기 조종사. 가족은 반대했지만 추가 징병 소식을 듣고 자원했다. 2군 뱅가드 말단에서 시작해 미션마다 진급·훈장을 받는다 |")
w("| **제인** (HALO) | HAWKS 1군 센티널, 27세. 아름답고 냉정한 실력파 조종사이자 잭의 교관. 포로가 됐다가 잭에게 구출된 뒤 그를 사랑하게 된다 |")
w("")
for side, title in (("ALLY", "HAWKS (매 부대, 자유 연합) — 기본 선택에서 잭의 부대"), ("RIVAL", "EAGLES (독수리 부대, 북방 동맹) — 기본 선택에서 라이벌")):
    w(f"### {title}")
    w("")
    w("| 편성 | 역할 | 콜사인 · 이름 | 기체 | 직함 |\n|---|---|---|---|---|")
    for cid, r in cast.items():
        if r["Faction"] != side: continue
        grp = "1군" if "1군" in r["Title"] or "부대장" in r["Title"] else ("2군" if "2군" in r["Title"] else ("2군 (잭)" if cid == "CAST_PLAYER" else "—"))
        if cid == "CAST_PLAYER": grp = "2군 → 1군"
        role = r["Role"].replace("ROLE_", "")
        w(f"| {grp} | {role} | **{r['Callsign']}** · {r['Name']} | {r['Aircraft'].replace('AIRCRAFT_', '') or '고른 기체'} | {r['Title']} |")
    if side == "RIVAL":
        w("| 2군 | 5역할 | (이름 없음) | — | 대사 없는 편대원 |")
    w("")
w("### 지휘부 · 세라크")
w("")
w("| 인물 | 소속 | 한 줄 묘사 |\n|---|---|---|")
for cid in ("CAST_BELL", "CAST_LANTERN", "CAST_CITADEL", "CAST_VARKAS", "CAST_KEEPER"):
    r = cast[cid]
    w(f"| **{r['Callsign']}** {('· ' + r['Name']) if r['Name'] else ''} | {({'ALLY_HQ': '자유 연합 사령부', 'RIVAL_HQ': '북방 동맹 사령부', 'SERAK': '세라크'}).get(r['Faction'], r['Faction'])} | {r['Title']} |")
w("| **\"그분\"** | SERAK | 끝까지 모습을 드러내지 않는다 (후속 떡밥) |")
w("")
w("## 3. 잭의 궤적 — 진급과 훈장")
w("")
w("| # | Episode | 🎖 진급 | 🎖 훈장 | 잭의 자리 |\n|---|---|---|---|---|")
seat = {"SC_A1_M1": "훈련병 → 2군 뱅가드", "SC_A1_M4": "1군 뱅가드로 콜업", "SC_A1_M5": "1군 에이스", "SC_A2_M3": "2군 지휘",
        "SC_A2_M4": "HAWKS 부대장 (IRONSIDE 유언)", "SC_A3_M4": "전사 · 세계의 영웅"}
for n, m in enumerate(missions, 1):
    w(f"| S{m['Act']}·E{m['Order']} | {m['Title']} | {m['Rank'] or '—'} | {m['Medal'] or '—'} | {seat.get(m['Id'], '')} |")
w("")
w("## 4. Season 3개 구조 한눈에")
w("")
w("| Season | 극 구조 | Episode | 잭에게 일어나는 일 |\n|---|---|---|---|")
acts = {}
for m in missions: acts.setdefault(m["Act"], []).append(m)
desc = {"1": ("설정 — 성장", "훈련병에서 1군 에이스로. 제인을 구하고, RAVEN 을 꺾는다. 결투가 끝나는 순간 하늘이 갈라진다"),
        "2": ("대립 — 연합", "EAGLES 와 한 편대. 제인의 고백. 궤도 결전 끝에 IRONSIDE 가 잭 대신 맞고, 유언으로 잭을 부대장에 앉힌다"),
        "3": ("해결 — 희생", "부대장 잭의 첫 지휘. 제인은 무전을 끊고 스스로를 내준다. 우주 장례 뒤 마지막 비행 — 잭은 심장부에 폭탄을 꽂고 돌아오지 않는다")}
for a, ms in acts.items():
    w(f"| Season {a} 「{ms[0]['ActTitle']}」 | {desc[a][0]} | {' · '.join(x['Title'] for x in ms)} | {desc[a][1]} |")
w("")
w("---")

def speak(L, mode):
    sp = L["Speaker"]
    if sp == "CAST_NARRATOR":
        t = L["Text"]
        if t.startswith("Season ") and " — " in t and len(t) < 30:
            w(f"`자막: {t}`"); w(""); return
        if t == "— 끝":
            w("`자막: — 끝 —`"); w(""); return
        w("**해설** (V.O.)")
    else:
        w(f"**{who(sp)}**" + ("" if mode == "room" else " (무전)"))
    w(L["Text"]); w("")

n = 0
for a, ms in acts.items():
    w(""); w(f"# Season {a} — {ms[0]['ActTitle']}"); w("")
    for m in ms:
        n += 1
        mid = m["Id"]; s = S[mid]
        ML = [L for L in lines if L["MissionId"] == mid]
        def T(tr): return [L for L in ML if L["Trigger"] == tr]
        w(f"## Season {a}, Episode {m['Order']}. {m['Title']}"); w("")
        aw = " · ".join(x for x in (m["Rank"], m["Medal"]) if x)
        w(f"> 🎖 {aw}  ·  {MAPK.get(m['MapId'], m['MapId'])}  ·  {m['Summary']}"); w("")
        # 브리핑
        w(f"**S#{a}-{m['Order']}-1. {s[0]}**"); w(""); w(f"> {s[1]}"); w("")
        for L in T("Briefing"):
            if L["Id"] in D: w(f"> {D[L['Id']]}"); w("")
            speak(L, "room")
        # 도입
        w(f"**S#{a}-{m['Order']}-2. {s[2]}**"); w("")
        intro = T("Intro")
        if intro and intro[0]["Speaker"] == "CAST_NARRATOR" and intro[0]["Text"].startswith("Season "):
            speak(intro[0], "radio"); intro = intro[1:]
        w(f"> {s[3]}"); w("")
        for L in intro:
            if L["Id"] in D: w(f"> {D[L['Id']]}"); w("")
            speak(L, "radio")
        # 교전
        w(f"**S#{a}-{m['Order']}-3. {MAPK.get(m['MapId'], '')} 상공 — 교전**"); w(""); w(f"> {s[4]}"); w("")
        prev = None
        for L in ML:
            if L["Trigger"] in COND:
                if L["Id"] in D: w(f"> {D[L['Id']]}"); w("")
                if L["Trigger"] != prev: w(f"[조건: {COND[L['Trigger']]}]")
                prev = L["Trigger"]
                speak(L, "radio")
        w("── 성공 시 ──"); w("")
        for L in T("Win"):
            if L["Id"] in D: w(f"> {D[L['Id']]}"); w("")
            speak(L, "radio")
        w("── 실패 시 ──"); w("")
        for L in T("Lose"): speak(L, "radio")
        # 엔딩
        w(f"**S#{a}-{m['Order']}-4. {s[5]}**"); w(""); w(f"> {s[6]}"); w("")
        for L in T("Outro"):
            if L["Id"] in D: w(f"> {D[L['Id']]}"); w("")
            speak(L, "radio")
        w("---"); w("")

w("## 부록. 장면 수 · 대사 수"); w("")
w("| 미션 | 장면 | 대사 |\n|---|---|---|")
for m in missions:
    w(f"| {m['Title']} | 4 | {sum(1 for L in lines if L['MissionId'] == m['Id'])} |")
w(f"| **합계** | **{4 * len(missions)}** | **{len(lines)}** |"); w("")
w("## 미결정 · 확인 필요"); w("")
w("- 이름(HAWKS·EAGLES 제외)·대사는 전부 **가제**입니다. 잭·제인·IRONSIDE 등 새 인물의 외형(메타휴먼)은 아직 없습니다 — 지금 게임은 기존 조종사 외형·기체로 대신합니다 (D-43 미결정).")
w("- 주인공이 죽는 엔딩, 포로·장례 장면의 표현 수위는 **게임물 등급 분류 확인 사항**입니다 (CLAUDE.md 규칙 4 — 문서로 단정하지 않음).")
w("- Season 3 \"외계 행성 본진\" 전용 맵 · 세라크 전용 기체 모델 · 초대형 폭탄 연출은 아트 단계 (D-42 미결정 ③④⑤).")
w("- 진급·훈장은 **표시만** 합니다 — 보상은 기존 XP·Sky Coin 그대로이며 기체 성능에 영향이 없습니다 (P8).")
open(sys.argv[2], "w", encoding="utf-8", newline="").write("\n".join(out) + "\n")
print("ok", len(lines))
