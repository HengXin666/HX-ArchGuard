"""风险分级: 读取 rules.toml, 判断请求是否高风险。"""
from __future__ import annotations

import fnmatch
import logging
import os
import tomllib
from dataclasses import dataclass, field
from importlib import resources
from pathlib import Path

from .request import AuthRequest

log = logging.getLogger(__name__)

_VALID_KEYS = {"id", "title", "actions", "programs", "paths", "operands_are_paths", "skip_first_operand"}


@dataclass(frozen=True)
class Rule:
    id: str
    title: str
    actions: tuple[str, ...]
    programs: tuple[str, ...] = ()
    paths: str = "any"
    operands_are_paths: bool = False
    skip_first_operand: bool = False


@dataclass(frozen=True)
class Risk:
    high: bool
    rule_id: str = ""
    title: str = ""
    reasons: tuple[str, ...] = field(default_factory=tuple)


LOW = Risk(high=False)


def _rule_from_dict(d: dict) -> Rule:
    unknown = set(d) - _VALID_KEYS
    if unknown:
        raise ValueError(f"规则 {d.get('id', '?')} 含未知字段: {sorted(unknown)}")
    if not d.get("id") or not d.get("actions"):
        raise ValueError("规则必须有 id 和 actions")
    paths = d.get("paths", "any")
    if paths not in ("any", "outside_home"):
        raise ValueError(f"规则 {d['id']}: paths 只能是 any 或 outside_home")
    return Rule(
        id=str(d["id"]),
        title=str(d.get("title", d["id"])),
        actions=tuple(d["actions"]),
        programs=tuple(d.get("programs", ())),
        paths=paths,
        operands_are_paths=bool(d.get("operands_are_paths", False)),
        skip_first_operand=bool(d.get("skip_first_operand", False)),
    )


def default_rules_text() -> str:
    return resources.files("hx_polkit_agent").joinpath("data/rules.toml").read_text("utf-8")


def load_rules(user_file: Path | None = None, default_text: str | None = None) -> list[Rule]:
    """内置规则 + 用户追加规则; 用户文件的 disable 可停用内置规则。

    用户文件解析失败时只记日志并忽略它 (保留内置规则, 绝不因此放宽)。
    """
    base = tomllib.loads(default_text if default_text is not None else default_rules_text())
    rules = [_rule_from_dict(r) for r in base.get("rule", [])]
    if user_file and user_file.exists():
        try:
            extra = tomllib.loads(user_file.read_text("utf-8"))
            disabled = set(extra.get("disable", []))
            rules = [r for r in rules if r.id not in disabled]
            rules += [_rule_from_dict(r) for r in extra.get("rule", [])]
        except (OSError, ValueError, tomllib.TOMLDecodeError) as e:
            log.error("用户规则文件 %s 无效, 已忽略: %s", user_file, e)
    return rules


class RiskClassifier:
    def __init__(self, rules: list[Rule], home: str | None = None):
        self.rules = rules
        self.home = os.path.realpath(home or os.path.expanduser("~"))

    def classify(self, req: AuthRequest) -> Risk:
        for rule in self.rules:
            reason = self._match(rule, req)
            if reason is not None:
                return Risk(True, rule.id, rule.title, (reason,) if reason else ())
        return LOW

    # ------------------------------------------------------------------
    def _match(self, rule: Rule, req: AuthRequest) -> str | None:
        if not any(fnmatch.fnmatchcase(req.action_id, pat) for pat in rule.actions):
            return None
        if req.program:
            if rule.programs:
                base = os.path.basename(req.program)
                if not any(fnmatch.fnmatchcase(base, pat) for pat in rule.programs):
                    return None
        elif rule.paths == "outside_home":
            return None  # 没有命令行就无法谈路径
        if rule.paths == "outside_home":
            outside = self._outside_home_paths(rule, req)
            if not outside:
                return None
            return "家目录之外: " + ", ".join(outside[:3])
        return ""

    def _outside_home_paths(self, rule: Rule, req: AuthRequest) -> list[str]:
        argv = req.argv()[1:]
        operands: list[str] = []
        end_opts = False
        for arg in argv:
            if not end_opts and arg == "--":
                end_opts = True
                continue
            if not end_opts and arg.startswith("-") and arg != "-":
                # 形如 --target-directory=/etc 的选项值也要检查
                if "=" in arg:
                    operands.append(arg.split("=", 1)[1])
                continue
            operands.append(arg)
        if rule.skip_first_operand and operands:
            operands = operands[1:]
        out = []
        for op in operands:
            value = op.split("=", 1)[1] if ("=" in op and not op.startswith("/")) else op  # dd of=/dev/sda
            if not value:
                continue
            looks_like_path = "/" in value or value.startswith(("~", "."))
            if not looks_like_path and not rule.operands_are_paths:
                continue
            if not self._inside_home(value):
                out.append(value)
        return out

    def _inside_home(self, value: str) -> bool:
        if value.startswith("~/") or value == "~":
            value = self.home + value[1:]
        if not os.path.isabs(value):
            return False  # 相对路径: pkexec 的工作目录无法确定, 按家目录外处理
        real = os.path.realpath(value)  # 解析 .. 与符号链接
        # $HOME 本身不算「家目录之内」: `rm -rf ~` 必须是高风险
        return real.startswith(self.home + os.sep)
