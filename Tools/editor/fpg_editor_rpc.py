"""에디터 안 작업 러너 — 에디터를 한 번 띄워 두고 Python 작업 파일을 차례로 실행합니다.

editor_rpc.ps1 이 이 파일을 -ExecCmds="py ..." 로 실행하고, 작업은 inbox/*.py 로 넣습니다.
결과(표준 출력 + 예외)는 outbox/<이름>.txt 에 남습니다.

⚠️ 2026-12-05 크래시 (UECC-...5DC26453, python311 EXCEPTION_ACCESS_VIOLATION):
임시 러너가 slate 틱 콜백을 등록한 채로, 작업 안에서 quit_editor() 를 불러 에디터를 닫았습니다.
에디터 종료 때 파이썬 정리(Py_Finalize) 중에 남아 있던 콜백·작업 전역 객체를 건드리다 죽었고,
그 결과 사용자 화면에 "FPG Crash Reporter" 창이 떴습니다. 이 러너는:
  1) 종료는 작업이 아니라 러너가 합니다 — 작업은 request_quit() 만 부릅니다 (또는 editor_rpc.ps1 -Quit).
  2) 닫기 전에 콜백 해제 → 작업 전역 비우기 → gc → stdout 복구 → 다음 틱에 quit_editor().
  3) 사람이 창을 닫아도 파이썬 종료 콜백에서 같은 정리를 합니다.
"""

import gc
import glob
import io
import os
import sys
import traceback

import unreal

ROOT = os.environ.get("FPG_RPC_DIR") or os.path.join(unreal.Paths.project_saved_dir(), "FPGRpc")
IN, OUT = os.path.join(ROOT, "inbox"), os.path.join(ROOT, "outbox")
os.makedirs(IN, exist_ok=True)
os.makedirs(OUT, exist_ok=True)


class _Runner:
    def __init__(self):
        self.globals = {}
        self.busy = False
        self.quit_requested = False
        self.handle = None
        self.reset_globals()
        self.handle = unreal.register_slate_post_tick_callback(self.tick)
        try:
            unreal.register_python_shutdown_callback(self.cleanup)
        except AttributeError:   # 오래된 엔진 — 없으면 request_quit 경로만 안전
            pass

    def reset_globals(self):
        self.globals.clear()
        self.globals.update({"__name__": "__fpg_rpc__", "unreal": unreal, "request_quit": self.request_quit})

    def request_quit(self):
        self.quit_requested = True

    def cleanup(self):
        """콜백 해제 · 작업 전역 비우기 · gc. 여러 번 불려도 됩니다."""
        if self.handle is not None:
            try:
                unreal.unregister_slate_post_tick_callback(self.handle)
            except Exception:  # noqa: BLE001 — 종료 중엔 이미 풀렸을 수 있음
                pass
            self.handle = None
        self.globals.clear()
        sys.stdout = sys.__stdout__ or sys.stdout
        gc.collect()

    def run_one(self, path):
        name = os.path.splitext(os.path.basename(path))[0]
        with open(path, encoding="utf-8-sig") as fh:   # PowerShell 5 Set-Content 는 BOM 을 붙입니다
            src = fh.read()
        os.remove(path)
        if name.startswith("__quit__"):
            self.quit_requested = True
            src = ""
        buf = io.StringIO()
        old = sys.stdout
        sys.stdout = buf
        try:
            if src:
                exec(compile(src, path, "exec"), self.globals)
        except BaseException:  # noqa: BLE001 — 작업 실패도 결과 파일로 돌려줌
            buf.write("\nEXC\n" + traceback.format_exc())
        finally:
            sys.stdout = old
            with open(os.path.join(OUT, name + ".txt"), "w", encoding="utf-8") as fh:
                fh.write(buf.getvalue())

    def tick(self, _dt):
        if self.busy:
            return
        if self.quit_requested:
            self.cleanup()
            unreal.log("FPG RPC: 정리 끝 — 에디터 닫기")
            unreal.SystemLibrary.quit_editor()
            return
        files = sorted(glob.glob(os.path.join(IN, "*.py")))
        if not files:
            return
        self.busy = True
        try:
            self.run_one(files[0])
        finally:
            self.busy = False


_runner = _Runner()
unreal.log(f"FPG RPC: 준비됨 ({ROOT})")
