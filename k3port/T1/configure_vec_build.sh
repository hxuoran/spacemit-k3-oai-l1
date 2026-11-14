#!/bin/bash
# Configure and build one X100 vectorized OAI tree beside the existing build.
# Does not modify cmake_targets/ran_build/build.
# Usage: configure_vec_build.sh [--foreground] <vec_o2|vec_o3|vec256_o3>
# Default detaches. Log: /opt/oai/k3_port/T1/<variant>.log
# Marker: /opt/oai/k3_port/T1/<variant>.done  (last line CONFIGURE <variant> PASS|FAIL: ...)
# vec256_o3 is fixed 256-bit RVV. Run it only on X100. See X100_ONLY.txt.
exec </dev/null
export LC_ALL=C

T1=/opt/oai/k3_port/T1
SRC=/opt/oai/openairinterface5g
OLD=$SRC/cmake_targets/ran_build/build
SCRIPT=$0
if command -v readlink >/dev/null 2>&1; then
  SCRIPT=$(readlink -f "$0" 2>/dev/null || printf '%s' "$0")
fi

foreground=0
variant=""
while [[ $# -gt 0 ]]; do
  case "$1" in
    --foreground) foreground=1; shift ;;
    -*)
      echo "usage: configure_vec_build.sh [--foreground] <vec_o2|vec_o3|vec256_o3>" >&2
      exit 2
      ;;
    *)
      if [[ -n "$variant" ]]; then
        echo "usage: configure_vec_build.sh [--foreground] <vec_o2|vec_o3|vec256_o3>" >&2
        exit 2
      fi
      variant=$1
      shift
      ;;
  esac
done

case "$variant" in
  vec_o2)
    EXTRA='-O2 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc'
    opt_tail='-O2'
    ;;
  vec_o3)
    EXTRA='-O3 -march=rv64gcv_zba_zbb_zbc_zbs_zvbb_zvbc'
    opt_tail='-O3'
    ;;
  vec256_o3)
    EXTRA='-O3 -march=rv64gcv_zvl256b_zba_zbb_zbc_zbs_zvbb_zvbc -mrvv-vector-bits=zvl'
    opt_tail='-O3'
    ;;
  *)
    echo "usage: configure_vec_build.sh [--foreground] <vec_o2|vec_o3|vec256_o3>" >&2
    exit 2
    ;;
esac

if [[ "$(hostname)" != "k3" ]]; then
  echo "configure_vec_build.sh: hostname=$(hostname) expected k3" >&2
  exit 1
fi

NEW=$SRC/cmake_targets/ran_build/build_${variant}
case "$NEW" in
  "$OLD"|"$OLD"/*)
    echo "configure_vec_build.sh: refusing to use the existing build directory" >&2
    exit 1
    ;;
esac

if [[ "$foreground" -eq 0 ]]; then
  mkdir -p "$T1"
  rm -f "$T1/${variant}.done"
  setsid nohup bash "$SCRIPT" --foreground "$variant" > "$T1/${variant}.log" 2>&1 &
  echo "detached pid=$! variant=$variant log=$T1/${variant}.log marker=$T1/${variant}.done"
  exit 0
fi

if [[ "${K3_T1_ON_X100:-}" != "1" ]]; then
  if ! command -v taskset >/dev/null 2>&1; then
    echo "CONFIGURE ${variant} FAIL: taskset not found" > "$T1/${variant}.done"
    exit 1
  fi
  export K3_T1_ON_X100=1
  exec taskset -c 0-7 bash "$SCRIPT" --foreground "$variant"
  echo "CONFIGURE ${variant} FAIL: taskset exec failed" > "$T1/${variant}.done"
  exit 1
fi

mkdir -p "$T1"
rm -f "$T1/${variant}.done"
lockdir=$T1/configure_${variant}.lockdir
if ! mkdir "$lockdir" 2>/dev/null; then
  oldpid=$(cat "$lockdir/pid" 2>/dev/null || true)
  if [[ -n "${oldpid}" ]] && kill -0 "$oldpid" 2>/dev/null; then
    echo "CONFIGURE ${variant} FAIL: another configure is running pid=${oldpid}" > "$T1/${variant}.done"
    exit 1
  fi
  rm -rf "$lockdir"
  mkdir "$lockdir"
fi
echo $$ > "$lockdir/pid"
trap 'rm -rf "$T1/configure_'"${variant}"'.lockdir"' EXIT

finish() {
  local rc=$1
  shift
  {
    echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: configure_vec_build.sh ${variant}"
    echo "build_dir=${NEW}"
    echo "flags=${EXTRA}"
    echo "opt_appended=${opt_tail}"
    printf '%s\n' "$*"
  } > "$T1/${variant}.done"
  printf '%s\n' "$*"
  sync
  exit "$rc"
}

echo "# machine=$(hostname) kernel=$(uname -r) date=$(date '+%F %T %Z') cmd: configure_vec_build.sh --foreground ${variant}"
echo "affinity_cpus=$(grep Cpus_allowed_list /proc/self/status 2>/dev/null || echo unknown)"
df -h /opt/oai || true
if ! command -v cmake >/dev/null 2>&1; then
  finish 1 "CONFIGURE ${variant} FAIL: cmake not found"
fi
if ! command -v ninja >/dev/null 2>&1; then
  finish 1 "CONFIGURE ${variant} FAIL: ninja not found"
fi
if [[ ! -f "$OLD/CMakeCache.txt" ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: missing $OLD/CMakeCache.txt"
fi
if [[ ! -f "$OLD/build.ninja" ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: missing $OLD/build.ninja"
fi

old_cache_m=$(stat -c %Y "$OLD/CMakeCache.txt")
old_ninja_m=$(stat -c %Y "$OLD/build.ninja")
guard_old() {
  local now_c now_n
  now_c=$(stat -c %Y "$OLD/CMakeCache.txt")
  now_n=$(stat -c %Y "$OLD/build.ninja")
  if [[ "$now_c" != "$old_cache_m" || "$now_n" != "$old_ninja_m" ]]; then
    finish 1 "CONFIGURE ${variant} FAIL: existing build CMakeCache.txt or build.ninja changed"
  fi
}

mkdir -p "$NEW" "$T1/wrap"
if [[ "$variant" == "vec256_o3" ]]; then
  cat > "$NEW/X100_ONLY.txt" <<'EOF'
vec256_o3 is compiled with -mrvv-vector-bits=zvl and zvl256b.
GCC documents that this code does not run correctly on a larger VLEN.
On k3 that means X100 only (VLEN 256). Do not run it on A100 (VLEN 1024).
run_t1.sh sets K3_SKIP_A100=1 for this variant. Do not call a100_exec.py on these binaries.
EOF
  cp -f "$NEW/X100_ONLY.txt" "$T1/X100_ONLY.txt"
fi
printf '%s\n' "$EXTRA" > "$NEW/K3_VARIANT.txt"

append_flags() {
  local old=$1
  if [[ -z "$old" ]]; then
    printf '%s' "$EXTRA"
  else
    printf '%s %s' "$old" "$EXTRA"
  fi
}

skip_cache_key() {
  local key=$1 type=$2
  case "$type" in
    INTERNAL|STATIC) return 0 ;;
  esac
  case "$key" in
    CMAKE_C_COMPILER_LAUNCHER|CMAKE_CXX_COMPILER_LAUNCHER) return 1 ;;
    CMAKE_C_COMPILER|CMAKE_CXX_COMPILER) return 0 ;;
    CMAKE_C_COMPILER_*|CMAKE_CXX_COMPILER_*) return 0 ;;
    CMAKE_C_IMPLICIT_*|CMAKE_CXX_IMPLICIT_*) return 0 ;;
    CMAKE_C_COMPILE_FEATURES|CMAKE_CXX_COMPILE_FEATURES) return 0 ;;
    CMAKE_C_SIZEOF_DATA_PTR|CMAKE_CXX_SIZEOF_DATA_PTR) return 0 ;;
    CMAKE_GENERATOR|CMAKE_CACHEFILE_DIR|CMAKE_HOME_DIRECTORY|CMAKE_PLATFORM_INFO_INITIALIZED) return 0 ;;
    *_BINARY_DIR) return 0 ;;
  esac
  return 1
}

GENERATOR=""
real_cc=""
real_cxx=""
ninja_bin=""
cmake_args=()
saw_c_flags=0
saw_cxx_flags=0
: > "$T1/${variant}.cache_keys.txt"
: > "$T1/${variant}.cache_points_at_old.txt"
section=none
while IFS= read -r line || [[ -n "$line" ]]; do
  line=${line%$'\r'}
  case "$line" in
    *"EXTERNAL cache entries"*) section=external ;;
    *"INTERNAL cache entries"*) section=internal ;;
  esac
  [[ "$line" =~ ^([A-Za-z0-9_]+):([A-Za-z]+)=(.*)$ ]] || continue
  key=${BASH_REMATCH[1]}
  type=${BASH_REMATCH[2]}
  value=${BASH_REMATCH[3]}
  if [[ "$key" == "CMAKE_GENERATOR" ]]; then
    GENERATOR=$value
  fi
  if [[ "$key" == "CMAKE_MAKE_PROGRAM" && -n "$value" ]]; then
    ninja_bin=$value
  fi
  if [[ "$key" == "CMAKE_C_COMPILER" ]]; then
    real_cc=$value
  fi
  if [[ "$key" == "CMAKE_CXX_COMPILER" ]]; then
    real_cxx=$value
  fi
  [[ "$section" == "external" ]] || continue
  # Orchestrator change 2026-11-14: an external entry whose value points into
  # the existing build directory is NOT passed on. On k3 the only such key is
  # FETCHCONTENT_BASE_DIR (.../ran_build/build/_deps, empty). Passing it would
  # let cmake write under the existing build. The new tree uses its own default.
  case "$value" in
    *"$OLD"*)
      printf '%s\n' "$key" >> "$T1/${variant}.cache_points_at_old.txt"
      echo "not passing ${key}: value points into the existing build"
      continue
      ;;
  esac
  if skip_cache_key "$key" "$type"; then
    continue
  fi
  if [[ "$key" == "CMAKE_C_FLAGS" ]]; then
    saw_c_flags=1
    value=$(append_flags "$value")
  elif [[ "$key" == "CMAKE_CXX_FLAGS" ]]; then
    saw_cxx_flags=1
    value=$(append_flags "$value")
  fi
  cmake_args+=("-D${key}=${value}")
  printf '%s\n' "$key" >> "$T1/${variant}.cache_keys.txt"
done < "$OLD/CMakeCache.txt"
if [[ "$saw_c_flags" -eq 0 ]]; then
  cmake_args+=("-DCMAKE_C_FLAGS=${EXTRA}")
  echo "CMAKE_C_FLAGS absent from external cache; passing variant flags alone"
  echo CMAKE_C_FLAGS >> "$T1/${variant}.cache_keys.txt"
fi
if [[ "$saw_cxx_flags" -eq 0 ]]; then
  cmake_args+=("-DCMAKE_CXX_FLAGS=${EXTRA}")
  echo "CMAKE_CXX_FLAGS absent from external cache; passing variant flags alone"
  echo CMAKE_CXX_FLAGS >> "$T1/${variant}.cache_keys.txt"
fi

if [[ "$GENERATOR" != "Ninja" ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: CMAKE_GENERATOR=${GENERATOR:-missing} expected Ninja"
fi
if [[ -z "$real_cc" || ! -x "$real_cc" ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: CMAKE_C_COMPILER missing or not executable (${real_cc:-empty})"
fi
if [[ -z "$ninja_bin" || ! -x "$ninja_bin" ]]; then
  ninja_bin=$(command -v ninja)
fi

write_wrap() {
  local dest=$1 real=$2 opt=$3
  {
    echo '#!/bin/bash'
    echo '# Generated by configure_vec_build.sh. Last -O wins over RelWithDebInfo -O2.'
    printf 'exec %q "$@" %s\n' "$real" "$opt"
  } > "$dest"
  chmod 755 "$dest"
}

wrap_cc=$T1/wrap/${variant}-cc
write_wrap "$wrap_cc" "$real_cc" "$opt_tail"
echo "wrapper_cc=$wrap_cc -> $real_cc $opt_tail"
cat "$wrap_cc"
wrap_cxx=""
if [[ -n "$real_cxx" && -x "$real_cxx" ]]; then
  wrap_cxx=$T1/wrap/${variant}-cxx
  write_wrap "$wrap_cxx" "$real_cxx" "$opt_tail"
  echo "wrapper_cxx=$wrap_cxx -> $real_cxx $opt_tail"
else
  echo "CMAKE_CXX_COMPILER not usable (${real_cxx:-empty}); C++ files are not wrapped"
fi

cmake_cmd=(cmake "${cmake_args[@]}" -DCMAKE_C_COMPILER="$wrap_cc")
if [[ -n "$wrap_cxx" ]]; then
  cmake_cmd+=(-DCMAKE_CXX_COMPILER="$wrap_cxx")
fi
cmake_cmd+=(-G "$GENERATOR" -S "$SRC" -B "$NEW")
echo "cmake_argv_count=${#cmake_cmd[@]}"
"${cmake_cmd[@]}"
cmake_rc=$?
guard_old
if [[ "$cmake_rc" -ne 0 ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: cmake exit=${cmake_rc}"
fi

if command -v readlink >/dev/null 2>&1; then
  new_real=$(readlink -f "$NEW" 2>/dev/null || true)
  old_real=$(readlink -f "$OLD" 2>/dev/null || true)
  if [[ -n "$new_real" && "$new_real" == "$old_real" ]]; then
    finish 1 "CONFIGURE ${variant} FAIL: new build resolved to the existing build"
  fi
fi
if [[ ! -f "$NEW/build.ninja" ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: cmake did not write $NEW/build.ninja"
fi

# Append -O so it is last in the ninja FLAGS line (visible). The wrapper
# appends the same -O again at exec, in case ninja regenerates build.ninja.
march_token=${EXTRA#*-march=}
march_token=${march_token%% *}
if ! sed -i -E "s/^(  FLAGS =.*)$/\\1 ${opt_tail}/" "$NEW/build.ninja"; then
  finish 1 "CONFIGURE ${variant} FAIL: sed could not patch build.ninja"
fi
sample=$(grep -F -- "-march=${march_token}" "$NEW/build.ninja" | grep -F 'FLAGS = ' | head -n 1 || true)
echo "sample_FLAGS_tail=${sample: -400}"
case "$sample" in
  *" ${opt_tail}") ;;
  *)
    finish 1 "CONFIGURE ${variant} FAIL: no build.ninja line has -march=${march_token} and ends with ${opt_tail}"
    ;;
esac
if [[ "$variant" == "vec256_o3" && "$sample" != *"-mrvv-vector-bits=zvl"* ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: sampled line has no -mrvv-vector-bits=zvl"
fi
guard_old

"$ninja_bin" -C "$NEW" -j 8 nr_ulsim nr_dlsim ldpctest ldpc ldpc_orig ldpc_spacemit dfts dfts_spacemit
ninja_rc=$?
guard_old
sample_after=$(grep -F -- "-march=${march_token}" "$NEW/build.ninja" | grep -F 'FLAGS = ' | head -n 1 || true)
echo "sample_FLAGS_tail_after_ninja=${sample_after: -400}"
case "$sample_after" in
  *" ${opt_tail}") echo "ninja left the appended ${opt_tail} in place" ;;
  *) echo "NOTE: ninja regenerated build.ninja and dropped the appended ${opt_tail}. The wrapper still appends it." ;;
esac
if [[ "$ninja_rc" -ne 0 ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: ninja exit=${ninja_rc}"
fi

missing=""
for f in nr_ulsim nr_dlsim ldpctest libldpc.so libldpc_orig.so libldpc_spacemit.so libdfts.so; do
  if [[ ! -e "$NEW/$f" ]]; then
    missing="${missing} ${f}"
  fi
done
if [[ -n "$missing" ]]; then
  finish 1 "CONFIGURE ${variant} FAIL: ninja exit=0 but missing:${missing}"
fi
finish 0 "CONFIGURE ${variant} PASS"
