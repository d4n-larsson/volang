#!/bin/sh
# `make quick [AREA=a,b]`: the tests of the areas a change touches, for the steps between edits.
# `make test` (everything) is still what completes a change (constitution, quality gates).
#
# With no AREA, the areas come from the files changed since the last commit (git diff, staged and
# not, and new files). A file this table does not know, or one every area depends on (vo.h, the VM,
# the runtime core, the Makefile), selects `all`: the whole of `make test`. Each step prints its time.
# VO_BIN (set by `make ARCH=...`) selects the build, as for every suite.
set -u
root=$(cd "$(dirname "$0")/.." && pwd)
cd "$root" || exit 1

# area: case directories (golden and step cases) | scripts (under tests/, with arguments)
cases() {
    case $1 in
    math) echo "math doc library" ;; # spec 117
    format) echo "format check lex doc" ;;
    regex) echo "regex lex doc" ;;
    sqlite) echo "sqlite sqlite_steps generic fmt lex doc" ;;
    structure) echo "structure test test_steps check" ;;
    serve_workers) echo "serve serve_concurrent serve_workers_steps replay" ;;
    web) echo "json_derive annotations web web_steps generic json" ;;
    effects) echo "effect_sets effects fmt tasks security packages" ;; # spec 050: scopes along the call path
    const) echo "const check effects effect_sets fmt query annotations format regex sqlite web doc" ;; # spec 031
    typed_errors) echo "typed_errors check generic prop tasks test run web doc" ;; # spec 032
    map_keys) echo "map_keys check bytes generic prop tasks test fmt doc" ;; # spec 033
    build) echo "build cli run replay packages" ;; # spec 034
    crypto) echo "crypto effects effect_sets replay tasks doc library" ;; # spec 035, 116
    image) echo "image doc" ;; # spec 068
    mcp) echo "cli query" ;; # spec 036
    grammars) echo "lex" ;; # spec 037
    lsp) echo "cli query edit fmt" ;; # spec 038
    tcp) echo "tcp effects effect_sets http https replay serve tasks doc" ;; # spec 039
    stream) echo "fs fs_steps process process_steps http replay tcp doc" ;; # spec 040
    bits) echo "lex fmt run check const doc" ;; # spec 043
    decimal) echo "run check doc" ;; # spec 044
    web_security) echo "web_security web doc crypto library" ;; # spec 045, 117
    recorded) echo "recorded_tests_steps replay test_steps test" ;; # spec 054
    ops) echo "log metrics web check effects effect_sets replay serve_workers_steps doc" ;; # spec 055
    consistency) echo "library check generic run fmt lex effects doc" ;; # spec 056
    imports) echo "imports imports_v03 multi packages library check parse fmt query edit doc effect_sets" ;; # spec 058
    lambdas) echo "lambda_types func generic check parse fmt run query" ;; # spec 059
    match) echo "value_match case_fields check parse fmt run query edit doc json prop clone" ;; # spec 060, 089
    iteration) echo "run check fmt doc" ;; # spec 046
    workers) echo "workers tasks test doc library" ;; # spec 047, 114
    terminal) echo "terminal workers test doc" ;; # spec 082
    https_serve) echo "http https https_steps serve serve_concurrent replay" ;; # spec 083
    events) echo "sse websocket web serve_workers_steps tcp doc" ;; # spec 063
    held) echo "held sse serve serve_concurrent serve_workers_steps doc" ;; # spec 070
    held_ws) echo "held_ws held websocket serve_workers_steps doc" ;; # spec 071
    teardown) echo "teardown held_ws serve_workers_steps doc" ;; # spec 072
    rooms) echo "rooms held_ws serve_workers_steps doc" ;; # spec 073
    migrations) echo "migrations sqlite sqlite_steps doc" ;; # spec 074
    zones) echo "time sleep_steps run check effects replay cli doc" ;; # spec 048
    bytes) echo "bytes bytes_steps run doc library" ;; # spec 116: library/base32
    float) echo "math json run text doc" ;;
    json) echo "json doc library" ;; # spec 117
    text) echo "text doc run library" ;;
    shared) echo "shared web effects doc" ;; # spec 149
    parquet) echo "parquet_steps bytes doc" ;; # spec 155
    path|cli_flags) echo "library doc" ;; # spec 114, 148
    matrix) echo "library doc" ;; # spec 115
    window) echo "library window effects doc" ;; # spec 167
    time) echo "time sleep_steps doc library" ;; # spec 114: library/intervals_lists_durations
    spec) echo "spec hole query annotations fmt cli test" ;; # spec 064
    init) echo "init cli" ;; # spec 096
    serve_listener) echo "tcp serve web" ;; # spec 097
    random) echo "random doc" ;;
    collections) echo "collections ordered doc library" ;; # spec 114
    http) echo "http https https_steps serve serve_concurrent replay security library" ;; # spec 114: library/http_helpers
    fs) echo "fs fs_steps process process_steps security" ;;
    front) echo "lex parse check effects func generic multi fmt hole contract prop spec" ;;
    query) echo "query edit doc_examples" ;; # spec 067
    testing) echo "test test_steps coverage mutate spec" ;;
    tasks) echo "tasks tasks_steps" ;;
    trace) echo "trace replay" ;;
    packages) echo "packages multi" ;;
    docs) echo "doc doc_examples test query" ;; # spec 066
    cli) echo "cli run" ;;
    esac
}
scripts() { # one per line, with arguments
    case $1 in
    math) echo "math_vectors.py" ;;
    format) printf '%s\n' apply_fixes.py catalog.py ref_examples.py "format_diff.py --quick" ;;
    regex) printf '%s\n' apply_fixes.py catalog.py doc_conformance.py "regex_diff.py --quick" ;;
    sqlite) printf '%s\n' apply_fixes.py catalog.py doc_conformance.py "sqlite_scope.py --quick" "sqlite_fuzz.py --count 1000" ;;
    structure) printf '%s\n' apply_fixes.py catalog.py structure_corpus.py ;;
    serve_workers) printf '%s\n' doc_conformance.py "serve_workers.py --quick" ;;
    web) printf '%s\n' doc_conformance.py "web_fuzz.py --quick" "form_parts.py --quick" ;;
    shared) printf '%s\n' ref_examples.py doc_conformance.py std_names.py "shared.py --quick" ;; # spec 149
    parquet) printf '%s\n' ref_examples.py doc_conformance.py std_names.py ;; # spec 155
    cli_flags) printf '%s\n' ref_examples.py doc_conformance.py std_names.py ;; # spec 148
    path) printf '%s\n' ref_examples.py doc_conformance.py "std_batch.py --group paths --quick" ;; # spec 114
    matrix) printf '%s\n' ref_examples.py doc_conformance.py matrix_seeds.py "matrix_speed.py --quick" ;; # spec 115
    window) printf '%s\n' ref_examples.py doc_conformance.py std_names.py window_seeds.py "../tools/window_font.py --check" window.py ;; # spec 167
    text) printf '%s\n' doc_conformance.py catalog.py ref_examples.py strings.py "std_gaps.py --quick" text_width.py "../tools/unicode_width.py --check" "../tools/html_entities.py --check" "std_batch.py --group html,text,csv --quick" ;; # spec 042, 088, 114, 117
    effects) printf '%s\n' fmt_corpus.py catalog.py effect_sets_records.py apply_fixes.py "scope_paths.py --count 300 --seed 1" "scope_fuzz.py --iterations 300 --seed 1" "scope_calls.py --iterations 300 --seed 1" anchored_scopes.py ;; # spec 050, 062, 086
    const) printf '%s\n' apply_fixes.py catalog.py fmt_corpus.py ref_examples.py const_equiv.py ;; # spec 031
    typed_errors) printf '%s\n' catalog.py apply_fixes.py ref_examples.py doc_conformance.py ;; # spec 032
    map_keys) printf '%s\n' catalog.py apply_fixes.py ref_examples.py doc_conformance.py ;; # spec 033
    build) printf '%s\n' catalog.py ref_examples.py build_examples.py ;; # spec 034
    crypto) printf '%s\n' catalog.py ref_examples.py doc_conformance.py crypto_vectors.py "std_batch.py --group crypto --quick" ;; # spec 035, 116
    image) printf '%s\n' doc_conformance.py std_names.py image_check.py "image_fuzz.py --count 2000" ;; # spec 068
    mcp) printf '%s\n' catalog.py ref_examples.py mcp.py ;; # spec 036
    grammars) echo grammars.py ;; # spec 037
    lsp) printf '%s\n' lsp.py mcp.py ;; # spec 038
    tcp) printf '%s\n' catalog.py ref_examples.py doc_conformance.py tcp.py ;; # spec 039
    stream) printf '%s\n' catalog.py ref_examples.py doc_conformance.py stream.py ;; # spec 040
    fs) printf '%s\n' "detached.py --quick" ;; # spec 087
    bits) printf '%s\n' catalog.py ref_examples.py doc_conformance.py bits.py ;; # spec 043
    decimal) printf '%s\n' ref_examples.py doc_conformance.py decimals.py ;; # spec 044
    web_security) printf '%s\n' ref_examples.py doc_conformance.py web_security.py "std_batch.py --group helpers --quick" ;; # spec 045, 117
    recorded) printf '%s\n' catalog.py ref_examples.py "recorded_tests.py --quick" ;; # spec 054
    ops) printf '%s\n' catalog.py apply_fixes.py doc_conformance.py "operations.py --quick" ;; # spec 055
    consistency) printf '%s\n' catalog.py apply_fixes.py std_names.py libchange_rows.py message_style.py "migrate_056.py --quick" ;; # spec 056
    imports) printf '%s\n' apply_fixes.py catalog.py ref_examples.py fmt_corpus.py "migrate_058.py --quick" ;; # spec 058
    lambdas) printf '%s\n' apply_fixes.py catalog.py ref_examples.py fmt_corpus.py lsp.py ;; # spec 059 (migrate_059.py --quick: T026)
    match) printf '%s\n' apply_fixes.py catalog.py ref_examples.py fmt_corpus.py lsp.py doc_conformance.py "clone_check.py --quick" ;; # spec 060, 089
    iteration) printf '%s\n' ref_examples.py doc_conformance.py catalog.py apply_fixes.py iteration.py ;; # spec 046
    workers) printf '%s\n' ref_examples.py doc_conformance.py catalog.py workers.py ;; # spec 047
    terminal) printf '%s\n' ref_examples.py doc_conformance.py terminal.py ;; # spec 082
    https_serve) printf '%s\n' ref_examples.py doc_conformance.py "https_serve.py --quick" "server_clients.py --quick" ;; # spec 083
    events) printf '%s\n' doc_conformance.py std_names.py "events.py --quick" ;; # spec 063
    held) printf '%s\n' doc_conformance.py std_names.py "held.py --quick" ;; # spec 070
    held_ws) printf '%s\n' doc_conformance.py std_names.py "held_ws.py --quick" ;; # spec 071
    teardown) printf '%s\n' doc_conformance.py std_names.py "teardown.py --quick" ;; # spec 072
    rooms) printf '%s\n' doc_conformance.py std_names.py "rooms.py --quick" ;; # spec 073
    migrations) printf '%s\n' catalog.py doc_conformance.py std_names.py "migrations.py --quick" ;; # spec 074
    zones) printf '%s\n' ref_examples.py doc_conformance.py time_check.py zones.py ;; # spec 048
    bytes) printf '%s\n' doc_conformance.py "gzip_check.py --quick" "std_batch.py --group crypto --quick" ;; # spec 085, 116
    float) printf '%s\n' math_vectors.py json_corpus.py json_stream.py ref_examples.py doc_conformance.py ;;
    json) printf '%s\n' json_corpus.py json_stream.py doc_conformance.py "std_batch.py --group helpers --quick" ;; # spec 117
    time) printf '%s\n' time_check.py doc_conformance.py "std_batch.py --group dates --quick" ;; # spec 114
    spec) printf '%s\n' catalog.py message_style.py spec_identity.py ;; # spec 064
    init) printf '%s\n' init_templates.py catalog.py message_style.py ;; # spec 096
    serve_listener) printf '%s\n' "serve_listener.py --quick" doc_conformance.py ref_examples.py ;; # spec 097
    text|random|collections) echo doc_conformance.py ;;
    http) printf '%s\n' https_interop.py "std_batch.py --group http --quick" "fetch.py --quick" ;; # spec 114, 153
    front) printf '%s\n' apply_fixes.py catalog.py fmt_corpus.py "fuzz.py --iterations 50 --seed 1" ;;
    packages) printf '%s\n' packages_check.py catalog.py ref_examples.py package_fetch.py package_git.py package_graphs.py ;;
    docs) printf '%s\n' ref_examples.py site_examples.py doc_conformance.py catalog.py example_forms.py ;; # spec 091
    query) printf '%s\n' lsp.py example_quiet.py catalog.py ;; # spec 067
    esac
}
# extra make targets
targets() {
    case $1 in
    math) echo "math-selftest cm-noasm" ;;
    http) echo "tls-selftest" ;;
    esac
}

# The area of one changed file; "all" when every area depends on it or it is unknown; "" for none.
area_of() {
    case $1 in
    src/math.c|src/math_libm.c|std/math.vo|third_party/core-math/*|third_party/shim/fenv.h|third_party/shim/math.h|third_party/shim/errno.h|tests/math/*|tests/math_*.py|tools/math_vectors_gen.py|tools/vendor_core_math.sh|tools/cm_noasm.awk) echo math ;;
    src/check_format.c|tests/format_diff.py) echo format ;; # spec 024 (before src/check*.c)
    src/regex.c|src/check_regex.c|std/regex.vo|tests/regex_*.py) echo regex ;; # spec 025
    src/sqlite_*.c|src/check_sqlite.c|std/sqlite.vo|third_party/sqlite/*|tests/sqlite_*.py) echo sqlite ;; # spec 026
    src/check_structure.c|tests/structure_*.py|tests/structure_seeds/*) echo structure ;; # spec 027
    src/serve.c|src/serve_workers.c|std/http.vo|tests/serve_workers*.py) echo serve_workers teardown serve_listener ;; # spec 028 (097)
    std/security.vo|tests/web_security.py) echo web_security ;; # spec 045
    src/libchange.c|tests/std_names.py|tests/libchange_rows.py|tests/message_style.py|tests/migrate_056.py|tools/vo_fix.vo) echo consistency ;; # spec 056
    src/rt_log.c|src/rt_metrics.c|src/check_ops.c|std/log.vo|std/metrics.vo|tests/operations.py) echo ops ;; # spec 055
    std/lists.vo|tests/iteration.py) echo iteration ;; # spec 046
    src/json_derive.c|src/check_web.c|std/web.vo|std/json.vo|tests/web_*.py) echo web ;; # spec 029
    src/check_const.c|tests/const_*.py) echo const ;; # spec 031
    src/loader.c|tests/migrate_058.py) echo imports front ;; # spec 058
    src/check_func.c|src/check_generic.c|tests/migrate_059.py) echo lambdas front ;; # spec 059
    src/rt_map.c|tests/map_keys_bench.py) echo map_keys ;; # spec 033
    src/build.c|tests/build_examples.py) echo build ;; # spec 034
    src/crypto.c|src/sha256.c|std/crypto.vo|tests/crypto_vectors.py) echo crypto ;; # spec 035
    src/image.c|src/image.h|src/image_wuffs.c|src/image_stbw.c|std/image.vo|third_party/wuffs/*|third_party/stb/*|tests/image_*.py|tools/make_test_images.py) echo image ;; # spec 068
    src/mcp.c|tests/mcp.py) echo mcp lsp ;; # spec 036 (the JSON reader is shared with vo lsp)
    src/lsp.c|src/jsonrpc.c|tests/lsp.py) echo lsp ;; # spec 038
    src/tcp.c|src/tls.c|src/net.c|std/tcp.vo|tests/tcp.py|tests/tcp_server.py) echo tcp serve_listener ;; # spec 039 (097)
    std/bits.vo|tests/bits.py|tests/bits/*) echo bits ;; # spec 043
    src/workers.c|std/workers.vo|tests/workers.py) echo workers ;; # spec 047
    src/terminal.c|std/terminal.vo|tests/terminal.py) echo terminal ;; # spec 082
    src/tls_front.c|tests/https_serve.py|tests/server_clients.py) echo https_serve ;; # spec 083
    src/held.c|tests/held.py) echo held ;; # spec 070
    src/held_ws.c|tests/held_ws.py) echo held_ws ;; # spec 071
    tests/teardown.py) echo teardown ;; # spec 072
    src/rooms.c|tests/rooms.py) echo rooms ;; # spec 073
    src/migrations.c|std/migrations.vo|tests/migrations.py) echo migrations ;; # spec 074
    src/ws.c|std/sse.vo|std/websocket.vo|tests/events.py|tests/ws_peer.py) echo events ;; # spec 063
    std/decimal.vo|tests/decimals.py) echo decimal ;; # spec 044
    src/fs.c|src/process.c|std/fs.vo|std/process.vo|tests/stream.py) echo stream fs ;; # spec 040
    editors/*|tests/grammars.py|site/pygments_vo/pygments_vo.py) echo grammars ;; # spec 037
    src/replay.c|src/testrun.c|tests/recorded_tests.py) echo recorded ;; # spec 054
    src/check_effects.c|src/fmt.c|tests/effect_sets_*.py|src/effects.c|src/rt_effects.c|tests/anchored_scopes.py) echo effects ;; # spec 030, 086
    src/num.c|src/stdprim.c) echo float ;;
    src/bytes.c|std/bytes.vo|tests/bytes/*|tests/bytes_*.py|tests/process_helpers/allbytes|tests/gzip_check.py) echo bytes ;;
    src/deflate.c) echo bytes web ;; # spec 151
    src/inflate.c) echo packages bytes ;; # spec 085: vo package's reader is also std.bytes' from_gzip
    std/json.vo) echo json ;;
    std/path.vo) echo path ;; # spec 114
    src/rt_shared.c|std/shared.vo|tests/shared.py) echo shared ;; # spec 149
    std/parquet.vo|tests/parquet_*.py) echo parquet ;; # spec 155
    std/cli.vo) echo cli_flags ;; # spec 148
    src/matrix.c|std/matrix.vo|tests/matrix_*.py) echo matrix ;; # spec 115
    src/canvas.c|src/window.c|src/window_font.c|std/window.vo|tests/window*.py|tools/window_font.py|third_party/misc-fixed/*) echo window ;; # spec 167
    tests/std_batch.py) echo "path text http time json" ;; # spec 114, 117
    std/text.vo|src/text.c|src/text_width.c|src/text_width_table.c|tools/unicode_width.py|tools/html_entities.py|tests/text_width.py|tests/std_gaps.py) echo text ;;
    std/time.vo|src/tz.c|tests/zones.py|third_party/tzdata/*|tools/vendor_tzdata.sh) echo zones ;; # spec 048
    tests/sleep_check.py) echo time ;;
    src/spec.c|tests/spec_identity.py|tests/spec_speed.py) echo spec ;; # spec 064
    src/init.c|templates/*|tests/init_templates.py) echo init ;; # spec 096
    tests/serve_listener.py) echo serve_listener ;; # spec 097
    std/random.vo) echo random ;;
    std/collections.vo|src/rt_coll.c) echo collections ;;
    third_party/shim/*) echo "math http" ;; # both vendored libraries
    std/http.vo|src/net.c|src/serve.c|src/tls.c|src/tls_libc.c|src/tls_*.h|src/replay.c|third_party/mbedtls/*|tests/tls/*|tests/http*.py|tests/https*.py|tests/tls*.py) echo http serve_listener ;;
    std/fs.vo|std/process.vo|src/fs.c|src/process.c|tests/process_helpers/*|tests/detached.py) echo fs ;;
    src/lex.c|src/parse.c|src/ast.c|src/check*.c|src/types.c|src/diag.c|src/fmt.c|src/effects*.c|src/loader.c) echo front ;;
    src/query.c|src/edit.c) echo query ;;
    src/testrun.c|src/rt_test.c|src/mutate.c|src/prop.c) echo testing ;;
    src/task.c) echo tasks ;;
    src/packages.c|src/sha256.c|src/fetch.c|src/untar.c|tests/package_fetch.py|src/gitfetch.c|src/sha1.c|src/pkgselect.c|tests/git_server.py|tests/package_git.py|tests/package_graphs.py) echo packages ;;
    src/doc.c|docs/*|site/*|tools/site.py) echo docs ;;
    tools/embed.py) echo "docs init" ;; # spec 096: also the templates
    tests/cases/*) rel=${1#tests/cases/}; d=${rel%%/*}; echo "dir:$d" ;;
    specs/*|README.md|.specify/*|examples/*|bench*/*|.claude/*) echo "" ;;
    *) echo all ;;
    esac
}

which=0
if [ "${1:-}" = --which ]; then which=1; shift; fi  # print the areas and stop
areas=${1:-}
if [ -z "$areas" ]; then
    changed=${QUICK_FILES:-$( (git diff --name-only HEAD; git ls-files --others --exclude-standard) | sort -u)}
    for f in $changed; do
        a=$(area_of "$f")
        [ -n "$a" ] && areas="$areas $a"
    done
    areas=$(echo $areas | tr ' ' '\n' | sort -u | tr '\n' ' ')
    if [ -z "$(echo $areas)" ]; then
        echo "quick: no tested files changed since the last commit (the build is up to date)"
        exit 0
    fi
    echo "quick: changed: $(echo $changed | tr '\n' ' ')"
fi
areas=$(echo "$areas" | tr ',' ' ')
if [ $which = 1 ]; then echo "quick: areas: $areas"; exit 0; fi
case " $areas " in
*" all "*) echo "quick: areas: all (a shared file changed): make test"; exec make -s --no-print-directory test ;;
esac
echo "quick: areas: $areas"

dirs="" ; scr="" ; tgt=""
for a in $areas; do
    case $a in
    dir:*) dirs="$dirs ${a#dir:}"; continue ;;
    esac
    c=$(cases "$a")
    if [ -z "$c" ]; then echo "quick: unknown area $a (known: path matrix window imports lambdas match math format regex sqlite structure serve_workers web effects const typed_errors map_keys build crypto image bytes float json text time random collections http fs front query testing tasks trace packages docs cli tcp stream bits decimal web_security iteration workers zones recorded spec)"; exit 2; fi
    dirs="$dirs $c"; scr="$scr
$(scripts "$a")"; tgt="$tgt $(targets "$a")"
done
dirs=$(echo $dirs | tr ' ' '\n' | sort -u | tr '\n' ' ')
scr=$(printf '%s\n' "$scr" | grep . | sort -u)
tgt=$(echo $tgt | tr ' ' '\n' | sort -u | tr '\n' ' ')

fail=0
log="$root/build/quick.log"
step() { # name, command...
    name=$1; shift
    t0=$(date +%s%N)
    "$@" >"$log" 2>&1; st=$?
    ms=$(( ($(date +%s%N) - t0) / 1000000 ))
    summary=$(grep -E '^(passed|[a-z_]+: |FAIL)' "$log" | tail -1)
    if [ $st = 0 ]; then echo "  ok   $name (${ms} ms) $summary"
    else echo "  FAIL $name (${ms} ms)"; grep -E 'FAIL|Error|error' "$log" | head -20; fail=1; fi
}
paths=""; for d in $dirs; do [ -d tests/cases/$d ] && paths="$paths tests/cases/$d"; done
[ -n "$paths" ] && step "golden cases:$dirs" tests/run.sh $paths
steps_paths=""; for p in $paths; do [ -n "$(find $p -name steps -print -quit)" ] && steps_paths="$steps_paths $p"; done
[ -n "$steps_paths" ] && step "step cases" python3 tests/steps.py $steps_paths
printf '%s\n' "$scr" | grep . > "$root/build/quick.scripts"
# The scripts run side by side, each with its own log, reported in order; those that time themselves against
# fixed limits run alone afterwards (as tests/run_scripts.py's ALONE).
i=0
while IFS= read -r s; do
    [ -f "tests/${s%% *}" ] || { echo "  skip $s (not created yet)"; continue; }
    case ${s%% *} in workers.py|stream.py|bits.py|iteration.py) echo "$s" >>"$root/build/quick.alone"; continue ;; esac
    i=$((i + 1))
    (log="$root/build/quick.log.$i"; step "$s" sh -c "python3 tests/$s" </dev/null >"$root/build/quick.out.$i") &
done < "$root/build/quick.scripts"
wait
k=1
while [ "$k" -le "$i" ]; do
    cat "$root/build/quick.out.$k"; grep -q '^  FAIL' "$root/build/quick.out.$k" && fail=1
    rm -f "$root/build/quick.out.$k" "$root/build/quick.log.$k"; k=$((k + 1))
done
if [ -f "$root/build/quick.alone" ]; then
    while IFS= read -r s; do step "$s" sh -c "python3 tests/$s" </dev/null; done < "$root/build/quick.alone"
    rm -f "$root/build/quick.alone"
fi
for t in $tgt; do step "make $t" make -s --no-print-directory $t; done
[ $fail = 0 ] && echo "quick: passed (make test before the change is complete)" || echo "quick: FAILED"
exit $fail
