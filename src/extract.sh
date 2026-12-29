#!/bin/bash

usage() {
	echo "用法: $0 [选项] [目录]"
	echo "选项:"
	echo "  -h, --help          显示帮助信息"
	echo "  -v, --verbose       显示详细输出"
	echo "  -o FILE             将结果输出到文件"
	echo "  --no-color          禁用彩色输出"
	echo "  --only-names        仅显示名称，不显示文件路径"
	echo "  --lang LANG         指定要提取的语言(c,cpp,asm,python,typescript,javascript,rust,all), 默认all"
	echo "  --max-depth N       限制 find 最大目录深度"
	echo "  --exclude-dir NAME  额外排除目录名, 可重复使用"
	echo "  --no-prune          禁用默认目录排除规则"
	echo "  --r2                使用 r2 静态扫描搜索范围内的 ELF 产物"
	echo "  --r2-arch ARCH      传给 r2 的架构参数, 例如 x86 或 arm"
	echo "  --r2-bits BITS      传给 r2 的位数参数, 例如 32 或 64"
	echo ""
	echo "示例:"
	echo "  $0 ~/kernel_dev                  # 扫描指定目录"
	echo "  $0 -o functions.txt ~/projects   # 将结果保存到文件"
	echo "  $0 --lang cpp ~/src             # 只提取C++代码"
	echo "  $0 --r2 --max-depth 3 ~/build   # 静态分析 build 下的 ELF"
	exit 0
}

VERBOSE=0
OUTPUT_FILE=""
NO_COLOR=0
ONLY_NAMES=0
SEARCH_DIR="."
LANGUAGES="all"
MAX_DEPTH=""
NO_PRUNE=0
R2_MODE=0
R2_ARCH=""
R2_BITS=""
EXCLUDE_DIRS=()
USER_EXCLUDE_DIRS=()
DEFAULT_PRUNE_DIRS=(.git .hg .svn .venv .venv-sglang __pycache__ node_modules target build dist .direnv artifacts result result-1 result-2 result-3 result-* benchmarks/cases third_party)

while [[ "$#" -gt 0 ]]; do
	case $1 in
	-h | --help) usage ;;
	-v | --verbose) VERBOSE=1 ;;
	-o)
		OUTPUT_FILE="$2"; shift
		;;
	--no-color) NO_COLOR=1 ;;
	--only-names) ONLY_NAMES=1 ;;
	--lang)
		LANGUAGES="$2"; shift
		;;
	--max-depth)
		MAX_DEPTH="$2"; shift
		;;
	--exclude-dir)
		USER_EXCLUDE_DIRS+=("$2"); shift
		;;
	--no-prune) NO_PRUNE=1 ;;
	--r2) R2_MODE=1 ;;
	--r2-arch)
		R2_ARCH="$2"; shift
		;;
	--r2-bits)
		R2_BITS="$2"; shift
		;;
	*) SEARCH_DIR="$1" ;;
	esac
	shift
done

if [[ ! -d "$SEARCH_DIR" ]]; then
	echo "错误: 目录 '$SEARCH_DIR' 不存在" >&2
	exit 1
fi

EXCLUDE_DIRS=("${USER_EXCLUDE_DIRS[@]}")
if [[ "$NO_PRUNE" == "0" ]]; then
	EXCLUDE_DIRS+=("${DEFAULT_PRUNE_DIRS[@]}")
fi
R2_EXCLUDE_DIRS=("${USER_EXCLUDE_DIRS[@]}" .git .hg .svn .venv .venv-sglang __pycache__ node_modules .direnv artifacts result result-* benchmarks/cases third_party)

if [[ "$NO_COLOR" == "1" ]]; then
	GREEN=""
	YELLOW=""
	BLUE=""
	MAGENTA=""
	CYAN=""
	NC=""
else
	GREEN='\033[0;32m'
	YELLOW='\033[0;33m'
	BLUE='\033[0;34m'
	MAGENTA='\033[0;35m'
	CYAN='\033[0;36m'
	NC='\033[0m'
fi

lang_enabled() {
	[[ "$LANGUAGES" == "all" ]] && return 0
	local old_ifs="$IFS"
	local lang
	IFS=',' read -ra langs <<<"$LANGUAGES"
	IFS="$old_ifs"
	for lang in "${langs[@]}"; do
		[[ "$lang" == "$1" ]] && return 0
	done
	return 1
}

emit_names() {
	local items="$1"
	if [[ "$ONLY_NAMES" == "1" ]]; then
		while IFS= read -r item; do
			printf '%s\n' "${item#*:}"
		done <<<"$items"
	else
		printf '%s\n' "$items"
	fi
}

FIND_ARGS=()

build_find_args() {
	FIND_ARGS=("$SEARCH_DIR")
	if [[ -n "$MAX_DEPTH" ]]; then
		FIND_ARGS+=("-maxdepth" "$MAX_DEPTH")
	fi
	FIND_ARGS+=("-type" "f")
	local -a excludes=("${EXCLUDE_DIRS[@]}")
	if [[ "${1:-}" == "r2" ]]; then
		excludes=("${R2_EXCLUDE_DIRS[@]}")
	fi
	local name
	for name in "${excludes[@]}"; do
		FIND_ARGS+=("-not" "-path" "*/${name}/*")
	done
}

scan_files() {
	build_find_args
	local -a args=("${FIND_ARGS[@]}")
	local first=1
	local ext
	for ext in "$@"; do
		if [[ "$first" == "1" ]]; then
			args+=("(" "-name" "$ext")
			first=0
		else
			args+=("-o" "-name" "$ext")
		fi
	done
	args+=(")")
	find "${args[@]}" -print
}

scan_all_files() {
	build_find_args r2
	find "${FIND_ARGS[@]}" -print
}

echo -e "${GREEN}正在扫描目录: ${YELLOW}$(realpath "$SEARCH_DIR")${NC}"
echo -e "${GREEN}扫描语言: ${YELLOW}$LANGUAGES${NC}"
if [[ -n "$OUTPUT_FILE" ]]; then
	echo -e "${BLUE}结果将保存到: ${YELLOW}$OUTPUT_FILE${NC}"
	: >"$OUTPUT_FILE"
fi

extract_c_functions() {
	local file="$1"
	if [[ $VERBOSE -eq 1 ]]; then
		echo -e "${BLUE}处理C/C++文件: ${YELLOW}$file${NC}" >&2
	fi

	local items
	items=$(awk '
        /^[ \t]*#define[ \t]+[A-Za-z_][A-Za-z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/[ \t]*$/, "");
            split($0, parts, /[ \t]+/);
            print "macro:" parts[2]
        }
        /^[ \t]*(typedef[ \t]+)?(enum|struct|union)[ \t]+[A-Za-z_][A-Za-z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/[ \t]*$/, "");
            if ($1 == "typedef") {
                type = $2;
                name = $3;
            } else {
                type = $1;
                name = $2;
            }
            print type ":" name
        }
        /^[ \t]*class[ \t]+[A-Za-z_][A-Za-z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/[ \t]*$/, "");
            print "class:" $2
        }
        /^[ \t]*static[ \t]+/ {
            line = $0
            sub(/^[ \t]*static[ \t]+/, "", line)
            if (line !~ /\(/ && line !~ /\)/ && line !~ /[{}]/ && line ~ /;/) {
                sub(/=[^;]*;.*$/, ";", line)
                sub(/;.*$/, "", line)
                sub(/\[[^]]*\]/, "", line)
                n = split(line, parts, /[ \t]+/)
                if (n > 0 && parts[n] != "") {
                    name = parts[n]
                    sub(/^\*+/, "", name)
                    print "static:" name
                }
            }
        }
        /^[ \t]*([A-Za-z_][A-Za-z0-9_]*[ \t*]+)+[A-Za-z_][A-Za-z0-9_]*[ \t]*\(/ {
            line = $0
            sub(/^[ \t]*/, "", line)
            sub(/[ \t]*$/, "", line)
            if (line !~ /;/ || line ~ /\{/) {
                if (line !~ /^[ \t]*(return|if|for|while|switch|case|catch|throw|new|delete)[ \t]+/) {
                    split(line, parts, /[ \t]*\([ \t]*/)
                    split(parts[1], decl, /[ \t]+/)
                    fname = decl[length(decl)]
                    sub(/^\*+/, "", fname)
                    if (fname !~ /^(if|for|while|switch|return|sizeof|typeof|case|catch|throw|new|delete)$/) {
                        print "function:" fname
                        params = line
                        sub(/^[^(]*\(/, "", params)
                        sub(/\)[ \t]*\{.*$/, "", params)
                        sub(/\)[ \t]*$/, "", params)
                        if (params !~ /^[ \t]*void[ \t]*$/ && params !~ /^[ \t]*$/) {
                            n = split(params, plist, /,/)
                            for (i = 1; i <= n; i++) {
                                p = plist[i]
                                sub(/^[ \t]+/, "", p)
                                sub(/[ \t]+$/, "", p)
                                if (p != "") {
                                    m = split(p, pparts, /[ \t]+/)
                                    pname = pparts[m]
                                    sub(/^\*+/, "", pname)
                                    sub(/\[[^]]*$/, "", pname)
                                    if (pname ~ /^[A-Za-z_][A-Za-z0-9_]*$/) {
                                        print "param:" pname
                                    }
                                }
                            }
                        }
                    }
                }
            }
        }
        ' "$file" | sort | uniq)

	if [[ -z "$items" ]]; then
		return
	fi

	if [[ $ONLY_NAMES -eq 1 ]]; then
		emit_names "$items"
		return
	fi

	echo -e "\n${GREEN} ${YELLOW}$file${NC}"
	echo -e "${GREEN}C/C++:${NC}"
	echo "$items" | while read -r item; do
		type=${item%%:*}
		name=${item#*:}
		case "$type" in
		"macro") echo -e "  - ${MAGENTA}macro: $name${NC}" ;;
		"struct") echo -e "  - ${CYAN}stru: $name${NC}" ;;
		"enum") echo -e "  - ${CYAN}enum: $name${NC}" ;;
		"union") echo -e "  - ${CYAN}union: $name${NC}" ;;
		"class") echo -e "  - ${GREEN}class: $name${NC}" ;;
		"function") echo -e "  - ${BLUE}func: $name${NC}" ;;
		"param") echo -e "  - ${MAGENTA}param: $name${NC}" ;;
		"static") echo -e "  - ${CYAN}static: $name${NC}" ;;
		*) echo -e "  - $type: $name" ;;
		esac
	done
}

extract_asm_functions() {
	local file="$1"
	if [[ $VERBOSE -eq 1 ]]; then
		echo -e "${BLUE}处理汇编文件: ${YELLOW}$file${NC}" >&2
	fi

	local items
	items=$(awk '
        /^[[:space:]]*([A-Za-z_.$][A-Za-z0-9_.$]*|[0-9]+)[[:space:]]*:/ {
            label = $0
            sub(/^[[:space:]]*/, "", label)
            sub(/[[:space:]]*:.*/, "", label)
            current = label
            print "label:" label
        }
        /^[[:space:]]*(call|bl|jal|jsr|bctrl|blr)[[:space:]]+/ {
            if (current == "") next
            target = $0
            sub(/^[[:space:]]*[^[:space:]]+[[:space:]]+/, "", target)
            sub(/[[:space:]]*;.*/, "", target)
            if (target != "") print "call:" current " -> " target
        }
        ' "$file" | sort -u)

	if [[ -z "$items" ]]; then
		return
	fi

	if [[ $ONLY_NAMES -eq 1 ]]; then
		echo "$items" | while read -r item; do
			type=${item%%:*}
			value=${item#*:}
			if [[ "$type" == "call" ]]; then
				value=${value#* -> }
			fi
			echo "$value"
		done
		return
	fi

	echo -e "\n${GREEN}file: ${YELLOW}$file${NC}"
	echo -e "${GREEN}labels/calls:${NC}"
	echo "$items" | while read -r item; do
		type=${item%%:*}
		value=${item#*:}
		case "$type" in
		"label") echo -e "  - ${BLUE}label: $value${NC}" ;;
		"call") echo -e "  - ${YELLOW}call: $value${NC}" ;;
		esac
	done
}

extract_python_functions() {
	local file="$1"
	if [[ $VERBOSE -eq 1 ]]; then
		echo -e "${BLUE}处理Python文件: ${YELLOW}$file${NC}" >&2
	fi

	local items
	items=$(awk '
        BEGIN { in_class = 0 }
        /^[ \t]*(async[ \t]+)?def[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\(.*$/, "");
            sub(/^async[ \t]+/, "");
            sub(/^def[ \t]+/, "");
            if (in_class) {
                print "method:" class_name "." $0
            } else {
                print "function:" $0
            }
        }
        /^[ \t]*class[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\(.*$/, "");
            sub(/^class[ \t]+/, "");
            class_name = $0;
            in_class = 1;
            print "class:" $0
        }
        /^[ \t]*[a-zA-Z_][a-zA-Z0-9_]*[ \t]*=[ \t]*[^ ]+/ {
            if (!in_class) {
                sub(/^[ \t]*/, "");
                sub(/[ \t]*=.*$/, "");
                print "variable:" $0
            }
        }
        /^[ \t]*$/ { in_class = 0 }
        ' "$file" | sort | uniq)

	if [[ -z "$items" ]]; then
		return
	fi

	if [[ $ONLY_NAMES -eq 1 ]]; then
		emit_names "$items"
		return
	fi

	echo -e "\n${GREEN}文件: ${YELLOW}$file${NC}"
	echo -e "${GREEN}Python元素列表:${NC}"
	echo "$items" | while read -r item; do
		type=${item%%:*}
		name=${item#*:}
		case "$type" in
		"function") echo -e "  - ${BLUE}func: $name${NC}" ;;
		"class") echo -e "  - ${GREEN}class: $name${NC}" ;;
		"method") echo -e "    - ${YELLOW}method: $name${NC}" ;;
		"variable") echo -e "  - ${CYAN}var: $name${NC}" ;;
		esac
	done
}

extract_js_functions() {
	local file="$1"
	if [[ $VERBOSE -eq 1 ]]; then
		echo -e "${BLUE}处理TypeScript/JavaScript文件: ${YELLOW}$file${NC}" >&2
	fi

	local items
	items=$(awk '
        BEGIN { in_class = 0 }
        /^[ \t]*(export[ \t]+)?(async[ \t]+)?function[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\(.*$/, "");
            sub(/^export[ \t]+/, "");
            sub(/^async[ \t]+/, "");
            sub(/^function[ \t]+/, "");
            print "function:" $0
        }
        /^[ \t]*(export[ \t]+)?(const|let|var)[ \t]+[a-zA-Z_][a-zA-Z0-9_]*[ \t]*=[ \t]*function[ \t]*\(/ {
            sub(/^[ \t]*/, "");
            sub(/[ \t]*=.*$/, "");
            sub(/^export[ \t]+/, "");
            sub(/^(const|let|var)[ \t]+/, "");
            print "function:" $0
        }
        /^[ \t]*(export[ \t]+)?(const|let|var)[ \t]+[a-zA-Z_][a-zA-Z0-9_]*[ \t]*=[ \t]*\(/ {
            sub(/^[ \t]*/, "");
            sub(/[ \t]*=.*$/, "");
            sub(/^export[ \t]+/, "");
            sub(/^(const|let|var)[ \t]+/, "");
            print "function:" $0
        }
        /^[ \t]*(export[ \t]+)?class[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\{.*$/, "");
            sub(/^export[ \t]+/, "");
            sub(/^class[ \t]+/, "");
            class_name = $0;
            in_class = 1;
            print "class:" $0
        }
        /^[ \t]*(public|private|protected)?[ \t]*(static[ \t]+)?(async[ \t]+)?[a-zA-Z_][a-zA-Z0-9_]*[ \t]*\(/ {
            if (in_class) {
                sub(/^[ \t]*/, "");
                sub(/\(.*$/, "");
                sub(/^(public|private|protected)[ \t]+/, "");
                sub(/^static[ \t]+/, "");
                sub(/^async[ \t]+/, "");
                print "method:" class_name "." $0
            }
        }
        /^[ \t]*(export[ \t]+)?(const|let|var)[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            if (!in_class) {
                sub(/^[ \t]*/, "");
                sub(/[ \t]*=.*$/, "");
                sub(/^export[ \t]+/, "");
                sub(/^(const|let|var)[ \t]+/, "");
                print "variable:" $0
            }
        }
        /^[ \t]*\}[ \t]*$/ { in_class = 0 }
        ' "$file" | sort | uniq)

	if [[ -z "$items" ]]; then
		return
	fi

	if [[ $ONLY_NAMES -eq 1 ]]; then
		emit_names "$items"
		return
	fi

	echo -e "\n${GREEN}文件: ${YELLOW}$file${NC}"
	echo -e "${GREEN}TypeScript/JavaScript元素列表:${NC}"
	echo "$items" | while read -r item; do
		type=${item%%:*}
		name=${item#*:}
		case "$type" in
		"function") echo -e "  - ${BLUE}func: $name${NC}" ;;
		"class") echo -e "  - ${GREEN}class: $name${NC}" ;;
		"method") echo -e "    - ${YELLOW}method: $name${NC}" ;;
		"variable") echo -e "  - ${CYAN}var: $name${NC}" ;;
		esac
	done
}

extract_rust_functions() {
	local file="$1"
	if [[ $VERBOSE -eq 1 ]]; then
		echo -e "${BLUE}处理Rust文件: ${YELLOW}$file${NC}" >&2
	fi

	local items
	items=$(awk '
        /^[ \t]*(pub[ \t]+)?fn[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\(.*$/, "");
            sub(/^pub[ \t]+/, "");
            sub(/^fn[ \t]+/, "");
            print "function:" $0
        }
        /^[ \t]*(pub[ \t]+)?struct[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\{.*$/, "");
            sub(/^pub[ \t]+/, "");
            sub(/^struct[ \t]+/, "");
            print "struct:" $0
        }
        /^[ \t]*(pub[ \t]+)?enum[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\{.*$/, "");
            sub(/^pub[ \t]+/, "");
            sub(/^enum[ \t]+/, "");
            print "enum:" $0
        }
        /^[ \t]*(pub[ \t]+)?trait[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\{.*$/, "");
            sub(/^pub[ \t]+/, "");
            sub(/^trait[ \t]+/, "");
            print "trait:" $0
        }
        /^[ \t]*(pub[ \t]+)?mod[ \t]+[a-zA-Z_][a-zA-Z0-9_]*/ {
            sub(/^[ \t]*/, "");
            sub(/\{.*$/, "");
            sub(/^pub[ \t]+/, "");
            sub(/^mod[ \t]+/, "");
            print "module:" $0
        }
        ' "$file" | sort | uniq)

	if [[ -z "$items" ]]; then
		return
	fi

	if [[ $ONLY_NAMES -eq 1 ]]; then
		emit_names "$items"
		return
	fi

	echo -e "\n${GREEN}文件: ${YELLOW}$file${NC}"
	echo -e "${GREEN}Rust元素列表:${NC}"
	echo "$items" | while read -r item; do
		type=${item%%:*}
		name=${item#*:}
		case "$type" in
		"function") echo -e "  - ${BLUE}func: $name${NC}" ;;
		"struct") echo -e "  - ${GREEN}stru: $name${NC}" ;;
		"enum") echo -e "  - ${CYAN}enum: $name${NC}" ;;
		"trait") echo -e "  - ${MAGENTA}trait: $name${NC}" ;;
		"module") echo -e "  - ${YELLOW}module: $name${NC}" ;;
		esac
	done
}

process_output() {
	if [[ -n "$OUTPUT_FILE" ]]; then
		tee -a "$OUTPUT_FILE"
	else
		cat
	fi
}

extract_r2_binary() {
	local file="$1"
	if ! command -v r2 >/dev/null 2>&1; then
		echo "[r2] radare2 is not installed; skipping $file" >&2
		return
	fi

	local -a r2_args=(r2 -2 -q -A)
	if [[ "$NO_COLOR" == "1" ]]; then
		r2_args+=("-e" "scr.color=0")
	fi
	if [[ -n "$R2_ARCH" ]]; then
		r2_args+=("-a" "$R2_ARCH")
	fi
	if [[ -n "$R2_BITS" ]]; then
		r2_args+=("-b" "$R2_BITS")
	fi

	echo -e "\n${GREEN}binary: ${YELLOW}$file${NC}"
	echo "functions(name addr size minaddr maxaddr stack insns locals args blocks):"
	if command -v jq >/dev/null 2>&1; then
		"${r2_args[@]}" -c 'aflj' "$file" 2>/dev/null |
			jq -r '.[] | select(.type == "fcn") |
                [.name, (.addr // "?"), (.size // "?"), (.minaddr // "?"), (.maxaddr // "?"),
                 (.stackframe // "?"), (.ninstrs // "?"), (.nlocals // "?"), (.nargs // "?"),
                 (.nbbs // "?")] | @tsv' |
			while IFS=$'\t' read -r name addr size minaddr maxaddr stack insns locals args blocks; do
				printf '  %-40s addr=%-8s size=%-5s span=%s-%s stack=%-3s insns=%-4s locals=%-2s args=%-2s blocks=%s\n' \
					"$name" "$addr" "$size" "$minaddr" "$maxaddr" "$stack" "$insns" "$locals" "$args" "$blocks"
			done
	else
		"${r2_args[@]}" -c 'afl' "$file" 2>/dev/null
	fi

	echo "calls(caller -> callee):"
	if command -v jq >/dev/null 2>&1; then
		"${r2_args[@]}" -c 'agCj' "$file" 2>/dev/null |
			jq -r '.[] | .name as $caller | .imports[]? | [$caller, .] | @tsv' |
			sort -u |
			while IFS=$'\t' read -r caller callee; do
				printf '  %-40s -> %s\n' "$caller" "$callee"
			done
	else
		"${r2_args[@]}" -c 'agC' "$file" 2>/dev/null
	fi
}

scan_directory() {

	if lang_enabled c; then
		scan_files '*.c' '*.h' | while read -r file; do
			extract_c_functions "$file"
		done | process_output
	fi

	if lang_enabled cpp; then
		scan_files '*.cpp' '*.hpp' '*.cc' '*.cxx' '*.hxx' | while read -r file; do
			extract_c_functions "$file"
		done | process_output
	fi

	if lang_enabled asm; then
		scan_files '*.asm' '*.s' '*.S' '*.nasm' | while read -r file; do
			extract_asm_functions "$file"
		done | process_output
	fi

	if lang_enabled python; then
		scan_files '*.py' | while read -r file; do
			extract_python_functions "$file"
		done | process_output
	fi

	if lang_enabled typescript || lang_enabled javascript; then
		scan_files '*.ts' '*.js' '*.tsx' '*.jsx' | while read -r file; do
			extract_js_functions "$file"
		done | process_output
	fi

	if lang_enabled rust; then
		scan_files '*.rs' | while read -r file; do
			extract_rust_functions "$file"
		done | process_output
	fi

	if [[ "$R2_MODE" == "1" ]]; then
		scan_all_files | while read -r file; do
			if file -b "$file" 2>/dev/null | grep -q '^ELF'; then
				extract_r2_binary "$file"
			fi
		done | process_output
	fi
}

scan_directory "$SEARCH_DIR"

echo -e "\n扫描完成!"
