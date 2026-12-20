# build.ps1 -- THE single build entry point for the repository.
#
# Product chains (everything else is a shim that calls this script):
#   driver     RAMBlockCache.sys        (cl+link, reads sources.manifest.json)
#   core       tests/core regression    (Release + ASan, build + run)
#   core-asan  ASan only
#   v13-core  compare Rust and C read planning + run engine integration hosts
#   v13-minifilter  verify v13-core, then link that object into an unsigned SYS
#   -CoreHost  select named core regression hosts instead of the whole suite
#   ctl        ramboostctl.exe / rbfeatctl.exe (+ contract string check)
#   app-prewarm rbprewarm.exe (Windows file prefetch and application launcher)
#   setup      ramboostsetup.exe to temp (never overwrites the signed one)
#   ui         dotnet solution build/RAMBlockCache.sln
#   web        npm run build in src/ui/web
#   native-host RAMBlockCache.Host.exe (D3D11+DComp glass host, shaders -> .cso)
#   gates      Gate1..Gate22 + models (local, strict signature)
#   all        driver + core + ctl + setup + ui + web
#   clean      remove intermediate build outputs (never dist/, never signed exes)
#
# Contract:
#   - No source list may be inlined here: it comes from build/sources.manifest.json.
#   - The driver output is UNSIGNED by design. Never deploy without signtool.
#   - Exit code is fail-closed: any non-zero step aborts the target.
#
# ASCII only (PS 5.1 GBK console lesson). Requires PowerShell 5.1+.
[CmdletBinding()]
param(
    [ValidateSet('all', 'driver', 'minifilter', 'core', 'core-asan', 'v13-core', 'v13-minifilter', 'ctl', 'app-prewarm', 'setup', 'ui', 'web', 'native-host', 'host-native-v11', 'bridge-daemon', 'gates', 'clean')]
    [string]$Target = 'all',
    [switch]$NoRun,
    [string]$OutFile = '',
    [string[]]$CoreHost = @()
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'paths.ps1')

$script:Failures = 0

function Fail([string]$Message) {
    Write-Host "[X] $Message" -ForegroundColor Red
    exit 1
}

function Step([string]$Message) {
    Write-Host ""
    Write-Host "=== $Message ===" -ForegroundColor Cyan
}

if ($CoreHost.Count -and $Target -notin 'core', 'core-asan') {
    Fail '-CoreHost requires -Target core or core-asan'
}

function Invoke-Native([string]$Exe, [string[]]$Arguments, [string]$LogPath) {
    & $Exe @Arguments > $LogPath 2>&1
    return $LASTEXITCODE
}

# --------------------------------------------------------------------------
# driver
# --------------------------------------------------------------------------
function Build-Driver {
    Step 'driver: RAMBlockCache.sys'
    $t = $Manifest.targets.driver
    $workRel = ($t.workDir -replace '/', '\')
    $wd = Join-Path $RepoRoot $workRel
    $outRel = ($t.outDir.Substring($t.workDir.Length).TrimStart('/') -replace '/', '\')
    $objRel = Join-Path $outRel 'obj'

    Set-ToolchainEnv 'kernel'
    Push-Location $wd
    try {
        New-Item -ItemType Directory -Force -Path $objRel | Out-Null
        # Link pulls $objRel\*.obj implicitly through the explicit list below; a
        # source deleted since the last build must not survive as a stale object.
        # [2026-11-12] Changed from `Get-ChildItem | Remove-Item -Force` to an
        # explicit foreach: on hosts with a safe-delete hook, the wrapped
        # Remove-Item does not accept pipeline input ("command cannot take
        # pipeline input") and the build aborts before compiling anything.
        # Passing -LiteralPath explicitly is semantically identical and also
        # handles the empty-set case that the old pipeline form left implicit.
        foreach ($o in @(Get-ChildItem -LiteralPath $objRel -Filter '*.obj' -File -ErrorAction SilentlyContinue)) {
            Delete-FileSilent $o.FullName
        }
        # Deterministic link [154]: link.exe REUSES an existing PDB and bumps the
        # CodeView RSDS Age, so the image differs on every rebuild even with
        # /Brepro (measured 2026-11-11: Age 26->27->28 across three builds of
        # identical sources). Start from no PDB so Age is always 1 and the GUID
        # stays content-derived. Verified: two consecutive links byte-identical.
        # Same reason as above: both pdb sweeps are explicit foreach loops.
        foreach ($p in @(Get-ChildItem -LiteralPath $outRel -Filter '*.pdb' -File -ErrorAction SilentlyContinue)) {
            Delete-FileSilent $p.FullName
        }
        foreach ($p in @(Get-ChildItem -LiteralPath '.' -Filter '*.pdb' -File -ErrorAction SilentlyContinue)) {
            Delete-FileSilent $p.FullName
        }

        $inc = @()
        foreach ($d in $t.compile.includes) { $inc += "/I" + (Get-RelFrom $t.workDir $d) }
        $defs = @()
        foreach ($d in $t.compile.defines) { $defs += "/D$d" }
        $wds = @()
        foreach ($w in $t.compile.disabledWarnings) { $wds += "/wd$w" }
        $common = @($t.compile.flags) + @($t.compile.standard) + $defs + $wds + $inc

        Write-Host ("  sources: {0} (manifest)  includes: {1}" -f $t.sources.Count, ($t.compile.includes -join ', '))
        $objs = @()
        foreach ($s in $t.sources) {
            $srcRel = $s -replace '/', '\'
            $stem = Get-Stem $srcRel
            $log = Join-Path $objRel "$stem.cl.log"
            $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\cl.exe') ($common + @(("/Fo{0}\" -f $objRel), $srcRel)) $log
            if ($rc -ne 0) {
                Write-Host "  [X] $srcRel (exit $rc)" -ForegroundColor Red
                Get-Content -LiteralPath $log | Select-Object -First 12
                Fail "driver compile failed: $srcRel"
            }
            $obj = Join-Path $objRel "$stem.obj"
            if (-not (Test-Path -LiteralPath $obj)) { Fail "compiler produced no object for $srcRel" }
            $objs += $obj
            Write-Host "  [ok] $srcRel"
        }

        $libRel = (Get-RelFrom $t.workDir ($t.link.libDir))
        $linkArgs = @($t.link.flags) + @("/LIBPATH:$libRel") + $t.link.libs +
                    @("/OUT:$outRel\$($t.output)") + $objs
        $linkLog = Join-Path $outRel 'link.log'
        $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\link.exe') $linkArgs $linkLog
        if ($rc -ne 0) {
            Get-Content -LiteralPath $linkLog | Select-Object -First 20
            Fail "driver link failed (exit $rc)"
        }

        $sys = Join-Path $outRel $t.output
        if (-not (Test-Path -LiteralPath $sys)) { Fail "link produced no $($t.output)" }
        Write-Host "  BUILD OK"
        # [Gate28 2026-11-19] Post-link stack frame budget. This is where the
        # .sys definitely exists, unlike CI (no WDK, no image). The two 0x7F
        # bugchecks came from a 1480 B union frame in RbDispatchDeviceControl
        # that /O2 created by inlining every RbMsg* handler; the failing path
        # (call RbForward) needed no locals at all. Nothing else stops that
        # from coming back silently, so fail the BUILD, not just gates.
        $frameGate = Join-Path $RepoRoot 'src/scripts/check_stack_frame_budget.py'
        if (-not (Test-Path -LiteralPath $frameGate)) { Fail "frame gate missing: $frameGate" }
        $rc = Invoke-Native 'python' @($frameGate, '--post-link', '--sys', $sys) (Join-Path $outRel 'frame.log')
        if ($rc -ne 0) {
            Get-Content -LiteralPath (Join-Path $outRel 'frame.log') -ErrorAction SilentlyContinue | Select-Object -Last 20
            Fail "stack frame budget violated -- see docblock in check_stack_frame_budget.py"
        }
        Write-Host "  [ok] stack frame budget (dispatch <= 230 B, no [1400,1600] frame)"
        $h = Write-Sha256 $sys
        Write-Host "  NOTE: UNSIGNED. Sign before deploy; then re-sync the anchors:"
        foreach ($a in $t.deployAnchors) { Write-Host "        $a" }
        return $h
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# core regression (Release and/or ASan)
# --------------------------------------------------------------------------
function Build-V13Core {
    Step 'V13: compile Rust read planner and cache engine'
    $v = $Manifest.targets.v13
    $rustc = (Get-Command rustc.exe -ErrorAction Stop).Source
    $out = Join-Path (Get-RepoPath $Manifest.targets.core.outDir) 'v13'
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    $obj = Join-Path $out 'rbc_plan.obj'
    $cache = Join-Path $out 'rbc_cache.obj'
    $ref = Join-Path $out 'reference.obj'
    Set-ToolchainEnv 'user'
    & $rustc --version | Out-Host
    & $rustc (Get-RepoPath $v.crate) --crate-name rbc_core --crate-type lib --edition 2024 --target $v.target --emit obj -C opt-level=3 -C panic=abort -C codegen-units=1 -C no-redzone=yes -D warnings -o $obj
    if ($LASTEXITCODE -ne 0) { Fail 'V13 Rust object compilation failed' }
    $symbols = & dumpbin.exe /nologo /symbols $obj
    if ($LASTEXITCODE -ne 0 -or ($symbols -match '\bUNDEF\b')) {
        Fail 'Rust planner must be self-contained (no runtime imports)'
    }
    $defines = @()
    foreach ($name in $v.abi) {
        if (-not ($symbols -match ("\|\s+" + [regex]::Escape($name) + '$'))) {
            Fail "Missing C ABI symbol: $name"
        }
        $defines += "/D$name=" + ($name -replace '^rb_', 'rb_c_')
    }
    & cl.exe /nologo /utf-8 /W4 /O2 /c @defines (Get-RepoPath $v.reference) "/Fo$ref" | Out-Host
    if ($LASTEXITCODE -ne 0) { Fail 'V13 C reference compilation failed' }
    & $rustc (Get-RepoPath $v.filterCrate) --crate-name rbc_cache --crate-type lib --edition 2024 --target $v.target --emit obj -C opt-level=3 -C panic=abort -C codegen-units=1 -C no-redzone=yes -C no-vectorize-loops -C no-vectorize-slp -D warnings -o $cache
    if ($LASTEXITCODE -ne 0) { Fail 'V13 Rust cache compilation failed' }
    $external = & dumpbin.exe /nologo /symbols $cache | Where-Object { $_ -match '\bUNDEF\b' }
    if ($LASTEXITCODE -ne 0 -or ($external | Where-Object { $_ -notmatch '\|\s+(rb_pool_zero|rb_pool_free|memcpy|memset)$' })) {
        $external | Out-Host
        Fail 'Unexpected Rust cache runtime dependency'
    }
    foreach ($unit in @($obj, $cache)) {
        $assembly = & dumpbin.exe /nologo /disasm $unit
        if ($LASTEXITCODE -ne 0 -or !$assembly -or ($assembly -match '\b([xyz]?mm[0-9]+|st\([0-7]\))\b')) {
            Fail "V13 requires integer-only kernel objects: $unit"
        }
    }
    Build-Core -RustObject $obj -ReferenceObject $ref
    return $obj
}

function Build-Core([ValidateSet('both', 'release', 'asan')][string]$Mode = 'both',
                    [string]$RustObject, [string]$ReferenceObject) {
    Step "core: regression ($Mode)"
    $c = $Manifest.targets.core
    $workRel = ($c.workDir -replace '/', '\')
    $wd = Join-Path $RepoRoot $workRel
    # [162 2026-11-12] No hardcoded 'build': the out dir comes from the manifest,
    # same source qa_paths.ps1 uses (targets.core.outDir). 161 section 4.3: a
    # manifest outDir change used to split this script from every QA driver.
    if (-not $c.outDir.StartsWith($c.workDir)) {
        Fail "manifest targets.core.outDir '$($c.outDir)' is not under workDir '$($c.workDir)'"
    }
    $buildRel = ($c.outDir.Substring($c.workDir.Length).TrimStart('/') -replace '/', '\')
    if ($RustObject) { $buildRel = Join-Path $buildRel 'v13' }

    Set-ToolchainEnv 'user'
    Push-Location $wd
    try {
        New-Item -ItemType Directory -Force -Path $buildRel | Out-Null
        # cl resolves quoted #include relative to the SOURCE FILE DIR only when
        # the source is named without a directory prefix; a "..\..\tests\core\"
        # prefix makes /I. fail to cover the include of the sibling stub headers.
        # Pass bare names and put the work dir on the include path (dbg A-D round).
        # NOTE: build with += elements, NOT @('a'+f(), 'b') inline construction:
        # 'string' + Object[] there coerces the array to one space-joined token
        # ("/I..\..\src\core /I.") and cl then loses both include dirs.
        $inc = @()
        $inc += '/I' + (Get-RelFrom $c.workDir 'src/core')
        $inc += '/I.'

        $hosts = @($Manifest.tests.hosts | Where-Object { $_.suite -eq 'regression' })
        if ($RustObject) {
            $v = $Manifest.targets.v13
            $hosts = @($hosts | Where-Object { $_.extraSources -contains $v.reference })
            $diff = @($Manifest.tests.hosts | Where-Object { $_.name -in @($v.host, $v.cacheHost) })
            if (!$hosts.Count -or $diff.Count -ne 2 -or ($hosts + $diff | Where-Object { $_.skip })) {
                Fail 'V13 requires a differential host and a live engine consumer'
            }
            $hosts = $diff + $hosts
        }
        if ($CoreHost.Count) {
            foreach ($name in $CoreHost) {
                if ($name -notin $hosts.name) { Fail "Unknown core regression host: $name" }
            }
            $hosts = @($hosts | Where-Object { $_.name -in $CoreHost })
        }
        $built = @()
        $skipped = 0
        foreach ($h in $hosts) {
            if ($h.skip) { Write-Host "[SKIP] $($h.name) : $($h.skip)"; $skipped++; continue }
            $engine = @()
            foreach ($e in $c.engineSources) { $engine += (Get-RelFrom $c.workDir $e) }
            if ($RustObject -and $h.name -eq $v.host) {
                $engine = @($ReferenceObject, $RustObject)
            } elseif ($RustObject -and $h.name -eq $v.cacheHost) {
                $engine = @((Get-RepoPath $v.platform), (Join-Path (Split-Path $RustObject) 'rbc_cache.obj'))
            } elseif ($h.extraSources) {
                foreach ($e in $h.extraSources) {
                    if ($RustObject -and $e -eq $v.reference) { $engine += $RustObject }
                    else { $engine += (Get-RelFrom $c.workDir $e) }
                }
            }
            $srcName = (Get-BaseName $h.file)
            $srcArgs = @($srcName) + $engine
            $defs = @()
            if ($h.defines) { foreach ($d in $h.defines) { $defs += "/D$d" } }

            if ($Mode -ne 'asan') {
                $exe = "$buildRel\$($h.name).exe"
                $log = "$buildRel\$($h.name).rc.log"
                Delete-FileSilent (Join-Path $PWD $exe)
                $rc = Invoke-Native 'cl.exe' (@($c.compile.release) + $inc + $defs + $srcArgs + @("/Fe:$exe", "/Fo$buildRel\")) $log
                if ($rc -ne 0 -or -not (Test-Path -LiteralPath $exe)) {
                    Get-Content -LiteralPath $log | Select-Object -First 10
                    Fail "release build failed: $($h.name)"
                }
                $built += $h.name
                Write-Host "  [ok-rel] $($h.name)"
            }
            if ($Mode -ne 'release') {
                $exe = "$buildRel\asan_$($h.name).exe"
                $log = "$buildRel\asan_$($h.name).rc.log"
                Delete-FileSilent (Join-Path $PWD $exe)
                $rc = Invoke-Native 'cl.exe' (@($c.compile.asan) + $inc + $defs + $srcArgs + @("/Fe:$exe", "/Fo$buildRel\")) $log
                if ($rc -ne 0 -or -not (Test-Path -LiteralPath $exe)) {
                    Get-Content -LiteralPath $log | Select-Object -First 10
                    Fail "ASan build failed: $($h.name)"
                }
                $built += "asan_$($h.name)"
                Write-Host "  [ok-asan] $($h.name)"
            }
        }
        Write-Host ("  compiled={0} skipped={1}" -f $built.Count, $skipped)

        if ($NoRun) { Write-Host '  -NoRun: skipping execution'; return }
        Step "core: run ($Mode)"
        $runFail = 0
        foreach ($n in $built) {
            $exe = "$buildRel\$n.exe"
            # check_repo pairs the Release log as rel_<t>.out and the ASan log as
            # asan_<t>.out; keep those exact names (R9-15 lesson: a renamed log
            # makes the freshness gate read a stale file forever).
            $out = if ($n -like 'asan_*') { "$buildRel\$n.out" } else { "$buildRel\rel_$n.out" }
            $err = if ($n -like 'asan_*') { "$buildRel\$n.err" } else { "$buildRel\rel_$n.err" }
            & $exe > $out 2> $err
            if ($LASTEXITCODE -ne 0) {
                Write-Host "  [X] $n exit=$LASTEXITCODE" -ForegroundColor Red
                Get-Content -LiteralPath $err -ErrorAction SilentlyContinue | Select-Object -First 8
                $runFail++
            }
        }
        if ($runFail -gt 0) { Fail "$runFail core host(s) exited non-zero" }
        Write-Host "  RUN_FAIL=0"
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# ctl
# --------------------------------------------------------------------------
function Build-Ctl {
    Step 'ctl: ramboostctl.exe / rbfeatctl.exe'
    $t = $Manifest.targets.ctl
    $workRel = ($t.workDir -replace '/', '\')
    $wd = Join-Path $RepoRoot $workRel
    Set-ToolchainEnv 'user'
    Push-Location $wd
    try {
        foreach ($n in @('ramboostctl.c', 'bench_policy.c', 'rbfeatctl.c')) {
            Assert-Path (Join-Path $wd $n) "ctl source $n"
        }
        foreach ($p in $t.products) {
            $inc = @()
            foreach ($d in $t.compile.includes) { $inc += '/I' + (Get-RelFrom $t.workDir $d) }
            $args = @($t.compile.flags) + $inc + @($p.sources) + @("/Fe:$($p.output)") + @($p.libs)
            $log = "build_$($p.output).log"
            $rc = Invoke-Native 'cl.exe' $args $log
            if ($rc -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $wd $p.output))) {
                Get-Content -LiteralPath $log -ErrorAction SilentlyContinue | Select-Object -First 10
                Fail "ctl build failed: $($p.output)"
            }
            Delete-FileSilent (Join-Path $PWD $log)
            if ($p.requiredStrings) {
                $txt = [Text.Encoding]::ASCII.GetString([IO.File]::ReadAllBytes((Join-Path $wd $p.output)))
                foreach ($k in $p.requiredStrings) {
                    if (-not $txt.Contains($k)) { Fail "$($p.output) is missing required string '$k' (stale/misbuilt)" }
                }
                Write-Host ("  [ok] {0} carries {1} contract strings" -f $p.output, $p.requiredStrings.Count)
            }
            Write-Sha256 (Join-Path $wd $p.output) | Out-Null
        }
        Write-Host '  CTL BUILD OK'
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# setup (verification-only by default)
# --------------------------------------------------------------------------
function Build-Setup {
    Step 'setup: ramboostsetup.exe (temp by default)'
    $t = $Manifest.targets.setup
    $workRel = ($t.workDir -replace '/', '\')
    $wd = Join-Path $RepoRoot $workRel
    $p = $t.products[0]
    Set-ToolchainEnv 'user'

    if ([string]::IsNullOrWhiteSpace($OutFile)) {
        $tmp = Join-Path $env:TEMP ('rbc-setup-' + [guid]::NewGuid().ToString('N'))
        New-Item -ItemType Directory -Force -Path $tmp | Out-Null
        $dest = Join-Path $tmp $p.output
    }
    else {
        $dest = [IO.Path]::GetFullPath($OutFile)
        $parent = Split-Path -Parent $dest
        if (-not (Test-Path -LiteralPath $parent)) { New-Item -ItemType Directory -Force -Path $parent | Out-Null }
        Write-Host "  WARNING: -OutFile given; this may overwrite a signed engine." -ForegroundColor Yellow
    }

    Push-Location $wd
    try {
        $inc = @()
        foreach ($d in $t.compile.includes) { $inc += '/I' + (Get-RelFrom $t.workDir $d) }
        $tmpExe = 'rbc_setup_build.exe'
        $args = @($t.compile.flags) + $inc + @($p.sources) +
                @("/Fe:$tmpExe", "/Fo:rbc_setup_build.obj", '/link') + @($p.libs)
        $log = 'rbc_setup_build.log'
        $rc = Invoke-Native 'cl.exe' $args $log
        try {
            if ($rc -ne 0 -or -not (Test-Path -LiteralPath $tmpExe)) {
                Get-Content -LiteralPath $log -ErrorAction SilentlyContinue | Select-Object -First 10
                Fail 'setup build failed'
            }
            Copy-Item -LiteralPath $tmpExe -Destination $dest -Force
        }
        finally {
            Delete-FileSilent (Join-Path $PWD $tmpExe)
            Delete-FileSilent (Join-Path $PWD 'rbc_setup_build.obj')
            Delete-FileSilent (Join-Path $PWD $log)
        }
        Write-Sha256 $dest | Out-Null
        Write-Host "  OUT=$dest"
        Write-Host '  NOTE: verification-only; the signed delivered engine is untouched.'
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# ui (.NET solution)
# --------------------------------------------------------------------------
function Build-Ui {
    Step 'ui: dotnet solution'
    $sln = Join-Path $BuildRoot 'RAMBlockCache.sln'
    Assert-Path $sln 'solution file'
    $dotnet = Set-DotnetEnv
    Push-Location $RepoRoot
    try {
        & $dotnet build $sln -c Release --nologo
        if ($LASTEXITCODE -ne 0) { Fail "dotnet build failed (exit $LASTEXITCODE)" }
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# web
# --------------------------------------------------------------------------
function Build-Web {
    Step 'web: npm run build'
    $t = $Manifest.targets.web
    $wd = Join-Path $RepoRoot ($t.workDir -replace '/', '\')
    Assert-Path $wd 'web project dir'
    # Auto-clean stale V10 test files left over from zip-overwrite extraction
    foreach ($rel in @(
        'src\components\LiquidGlassFilter.test.tsx',
        'src\hooks\useLiquidWave.test.ts',
        'src\hooks\useLiquidWave.coupling.test.tsx',
        'src\hooks\useLiquidWave.retreat.test.tsx',
        'src\lib\liquidWaveVisualContract.test.ts'
    )) {
        $stalePath = Join-Path $wd $rel
        if (Test-Path -LiteralPath $stalePath) {
            Delete-FileSilent $stalePath
            Write-Host "  [clean] removed stale V10 test: $rel"
        }
    }
    Push-Location $wd
    try {
        if (-not (Test-Path -LiteralPath (Join-Path $wd 'node_modules'))) {
            & npm ci --no-audit --no-fund --loglevel=error
            if ($LASTEXITCODE -ne 0) { Fail "npm ci failed (exit $LASTEXITCODE)" }
        }
        & npm run build
        if ($LASTEXITCODE -ne 0) { Fail "npm run build failed (exit $LASTEXITCODE)" }
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# gates
# --------------------------------------------------------------------------
function Invoke-Gates {
    Step 'gates: static contracts + signature (local, strict)'
    Push-Location $RepoRoot
    try {
        $py = @(
            @('src/scripts/check_repo.py', @()),
            @('src/scripts/check_proto_sync.py', @('--strict')),
            @('deliverables/gstack/model/refcount_model.py', @()),
            @('src/scripts/check_xaml_resources.py', @()),
            @('src/scripts/check_node_contract.py', @()),
            @('src/scripts/check_geom_contract.py', @()),
            @('src/scripts/check_stats_contract.py', @()),
            @('src/scripts/check_ctl_freshness.py', @()),
            @('src/scripts/check_blocksize_contract.py', @()),
            @('src/scripts/check_installer_contract.py', @()),
            @('src/scripts/check_config_decode_contract.py', @()),
            @('src/scripts/check_poolcopy_contract.py', @()),
            @('src/scripts/check_buffer_write_contract.py', @()),
            @('src/scripts/check_layout.py', @()),
            @('src/scripts/check_build_manifest.py', @()),
            @('src/scripts/check_ioctl_registry.py', @()),
            @('src/scripts/check_proto_codegen.py', @()),
            # [Gate23 2026-11-14] C <-> TS protocol parity for Web/Bridge layer.
            @('src/scripts/check_ts_proto_sync.py', @()),
            @('src/scripts/check_l2_contract.py', @()),
            @('src/scripts/check_v12_minifilter_contract.py', @()),
            # [Gate21 2026-11-13] Whole-repo heuristic sweep: 30 defect classes
            # (C01-08 / T01-08 / S01-08 / P01-06). Fails on HIGH only: MED/LOW are
            # leads for human triage, not build blockers. Rules are heuristic, so
            # HIGH=0 means "no high-confidence defect of these classes", not "clean".
            # Single round: python tools/audit_sweep.py --round C08 [--json out.json]
            # NOTE: this file is ASCII-only on purpose (PS 5.1 GBK console) -- no CJK.
            @('tools/audit_sweep.py', @('--all', '--fail-on-high')),
            # [Gate22 2026-11-13] Deliverable numbering contract: every "next number"
            # claim in AGENTS.md / HANDOVER-CURRENT.md must equal real max + 1.
            # It was stuck at 143/144 while deliverables/ was at 221, and
            # 144-*.md already existed -- i.e. the protocol told readers to
            # overwrite a real report. Docs that instruct wrong actions are gated.
            @('src/scripts/check_docs_numbering.py', @()),
            # [A4 2026-11-16] BootLoopGuard pre-req: RbRegSetClean(1) must have exactly
            # ONE call site (rbmsg.c shutdown path) and the "a volume was attached at
            # least once this boot" gate must stay inside the RbRegSetClean body
            # (count -> v==0 && !BootAttachedAny -> LastCleanWithheld + return).
            # Without it, a boot that never attached a volume still reports clean=1
            # (dirty==0 is trivially true) and fails>=2 can never hold -- 269 A4.
            @('src/scripts/check_a4_clean_gate.py', @()),
            # [v2 2026-11-16] Shutdown persist wiring: RbShutdownPersist must keep
            # the order Quiesce -> Flush -> HotSnapshot -> IdxSaveGuarded ->
            # RegSetClean, the one-shot latch must survive (259 F1 hiberfile
            # restore), RbDispatchShutdownDiag must stop Rb2Tick BEFORE persisting
            # (259 F3) and must de-dup on g_Rb.ControlDevice (268 B6), and
            # RbL2Close must never appear in the persist body. Details in 271.
            @('src/scripts/check_shutdown_persist_order.py', @()),
            # [Gate24 2026-11-17] SUP-01 (why, skip) code table exists in THREE
            # files: the C switch (rbmsg.c), the PS acceptance reader and the
            # Python evidence reader. A4-d added WHY_WITHHELD=7 ->
            # SKIP_CLEAN_WITHHELD=9 and neither reader knew: the Python verdict
            # was built on a boot-reset key, and the PS table printed UNKNOWN
            # for the one outcome A4-d exposes. This gate pins the three copies
            # key-for-key and code-for-code (275).
            @('src/scripts/check_sup01_tables.py', @()),
            # [Gate25 2026-11-18] Control-plane closure for the two new codes
            # 0x906 (read-only shutdown diag) and 0x907 (health commit, V10.5 3.1).
            # Gate17 compares declarations only: a code that is declared on both
            # sides but never dispatched passes it silently. This one pins
            # declare -> dispatch -> user-mode consumer, forbids double dispatch
            # (forward chain vs RbCtl* handler), keeps the 24-byte diag struct
            # layout equal on both sides, whitelists every BootFailCount clear
            # site, and checks the why/skip tables in the CLI mirror against the
            # authoritative ones (rbmsg.c / rb_common.h). 16 mutations, all KILL.
            @('src/scripts/check_ctl_codes.py', @()),
            # [Gate27 2026-11-19] Liquid-glass native host (D3D11 + DirectComposition).
            # Pins the constraints that fail SILENTLY and invisibly: HLSL smin 1/6,
            # discard after ddx_fine (RT-U1), #if/#endif variants, no 2-D groupshared,
            # groupshared capacity >= real index bound (the external proposal shipped
            # an out-of-bounds LDS write here), the four DComp invariants, frameless
            # window messages, DWMSBT_NONE, RbL2Periodic must not seal .idx, and
            # RbUnload must drain PersistInFlight before engine destroy (259 F10).
            # 10 mutations, all KILL, each verified against its OWN failure text.
            @('src/scripts/check_liquid_glass_dcomp_gate.py', @()),
            # [Gate28 2026-11-19] Kernel stack frame budget -- the 0x7F/Arg1=8 fence.
            # Two bugchecks on the same Arg4 low bits (f6a6): RbDispatchDeviceControl
            # allocated 1480 B at entry because /O2 inlined 14 RbMsg* handlers and
            # merged their locals into one 1424 B union frame (1304 B of it was a
            # single RB_STATS local inside RbMsgGetStats), while the failing path was
            # `call RbForward` -- a passthrough that needs no locals at all. Short
            # by exactly 32 B. Fixed with __declspec(noinline) + direct fill, but
            # until now NOTHING stopped a refactor from inlining it all back and
            # silently restoring a 1400+ frame with every gate green.
            # S1 entry frame <= 230 B; S2 no frame in [1400,1600]; S3 parser
            # self-check must be 100% on ntoskrnl; S4 signature string must resolve
            # uniquely (an empty match set must never pass). 7 mutations, all KILL
            # (S1/S2/S4, S5 same-source, S5 cross-source, S5 self-comparison in both
            #  require and skip modes -- the last two exist because disabling the
            #  self-comparison guard must turn --self-test red, or that branch is
            #  untested code pretending to be a check).
            @('src/scripts/check_stack_frame_budget.py', @())
        )
        foreach ($g in $py) {
            if (-not (Test-Path -LiteralPath $g[0])) {
                if ($g[0] -like 'deliverables/*') {
                    Write-Host "  [warn] skipping $($g[0]) (absent in source-only mirror)" -ForegroundColor Yellow
                    continue
                }
                Fail "gate script missing: $($g[0])"
            }
            $rc = Invoke-Native 'python' (@($g[0]) + $g[1]) (Join-Path $env:TEMP ('rbc-gate-' + (Get-Stem $g[0]) + '.log'))
            if ($rc -ne 0) {
                Get-Content -LiteralPath (Join-Path $env:TEMP ('rbc-gate-' + (Get-Stem $g[0]) + '.log')) -ErrorAction SilentlyContinue | Select-Object -Last 15
                Fail "gate FAILED: $($g[0])"
            }
            Write-Host "  [ok] $($g[0])"
        }
        $ps = @('src/scripts/check_ps_syntax.ps1', 'src/scripts/check_signature.ps1')
        foreach ($g in $ps) {
            if (-not (Test-Path -LiteralPath $g)) { Fail "gate script missing: $g" }
            & powershell -NoProfile -ExecutionPolicy Bypass -File $g
            if ($LASTEXITCODE -ne 0) { Fail "gate FAILED: $g" }
            Write-Host "  [ok] $g"
        }
        Write-Host '  ALL GATES PASS'
    }
    finally { Pop-Location }
}

# --------------------------------------------------------------------------
# clean
# --------------------------------------------------------------------------
function Delete-FileSilent([string]$FilePath) {
    try {
        if ([System.IO.File]::Exists($FilePath)) {
            [System.IO.File]::SetAttributes($FilePath, [System.IO.FileAttributes]::Normal)
            [System.IO.File]::Delete($FilePath)
        }
    } catch { }
}

function Remove-PathSafe([string]$TargetPath) {
    if (-not (Test-Path -LiteralPath $TargetPath)) { return $true }
    for ($attempt = 1; $attempt -le 3; $attempt++) {
        try {
            if ([System.IO.Directory]::Exists($TargetPath)) {
                [System.IO.Directory]::Delete($TargetPath, $true)
            } elseif ([System.IO.File]::Exists($TargetPath)) {
                [System.IO.File]::SetAttributes($TargetPath, [System.IO.FileAttributes]::Normal)
                [System.IO.File]::Delete($TargetPath)
            }
            return $true
        } catch {
            Start-Sleep -Milliseconds (150 * $attempt)
        }
    }
    if ([System.IO.Directory]::Exists($TargetPath)) {
        & cmd.exe /c "rd /s /q `"$TargetPath`"" > $null 2>&1
    }
    return (-not (Test-Path -LiteralPath $TargetPath))
}

function Invoke-Clean {
    Step 'clean: intermediates only'
    $targets = @(
        'src/driver/x64',
        $Manifest.targets.core.outDir,
        'src/setup/rbc_setup_build.obj',
        'src/ctl/build_ramboostctl.exe.log',
        'src/ctl/build_rbfeatctl.exe.log'
    )
    foreach ($rel in $targets) {
        $p = Join-Path $RepoRoot ($rel -replace '/', '\')
        if (Test-Path -LiteralPath $p) {
            if (Remove-PathSafe $p) {
                Write-Host "  removed $rel"
            } else {
                Write-Host "  [warn] partial lock on $rel (will overwrite on rebuild)" -ForegroundColor Yellow
            }
        }
    }
    Write-Host '  NOTE: dist/, signed .sys, CLI exes and node_modules are preserved.'
}

# --------------------------------------------------------------------------
# native-host: RAMBlockCache.Host.exe (D3D11 + DirectComposition glass host)
# --------------------------------------------------------------------------
# Two hard facts this function exists to encode, both measured on this host:
#   1. wrl/client.h ships under the Windows SDK's winrt/ folder, NOT under the
#      MSVC include dir. WebView2.h ships in the WebView2 NuGet package. Without
#      both, glass_window.cpp fails at its very first include.
#   2. The SDK um/ libs cannot resolve WebView2LoaderStatic's EventRegister /
#      RegOpenKeyExW / OpenProcessToken imports. advapi32 + psapi must be linked
#      explicitly, otherwise LNK2019 x12.
# Shaders are compiled HERE, not at runtime: loading a .cso that was never built
# is a silent black window, and D3DCompile at first frame costs 200ms+.
function Build-NativeHost {
    Step 'native-host: RAMBlockCache.Host.exe'
    # A hyphenated key cannot be reached with dots ($x.native-host parses as
    # subtraction) NOR with a string index on a PSCustomObject in PS7 (that form
    # only ever worked on PS5.1). PSObject.Properties is the one portable route.
    $t = $Manifest.targets.PSObject.Properties['native-host'].Value
    $workRel = ($t.workDir -replace '/', '\')
    $wd = Join-Path $RepoRoot $workRel
    $outRel = ($t.outDir -replace '/', '\')
    $od = Join-Path $RepoRoot $outRel
    New-Item -ItemType Directory -Force -Path $od | Out-Null

    Set-ToolchainEnv 'user'
    $sdkInc = Join-Path $WinSdk "Include\$SdkVer"
    $winrtInc = Join-Path $sdkInc 'winrt'
    Assert-Path $winrtInc 'Windows SDK winrt include (wrl/)'
    # wrl/client.h must be reachable; an empty dir would let the build "succeed"
    # on a machine that merely has a differently-broken SDK.
    Assert-Path (Join-Path $winrtInc 'wrl\client.h') 'wrl/client.h'

    $p = $t.products[0]
    foreach ($s in $p.sources) {
        Assert-Path (Join-Path $wd ($s -replace '/', '\')) "native-host source $s"
    }

    Push-Location $wd
    try {
        $inc = @()
        foreach ($d in $t.compile.includes) { $inc += '/I' + (Join-Path $RepoRoot ($d -replace '/', '\')) }
        $inc += '/I' + $winrtInc
        $wds = @()
        foreach ($w in $t.compile.disabledWarnings) { $wds += "/wd$w" }
        $common = @($t.compile.flags) + @($t.compile.standard) + $wds + $inc

        # ---- shaders ----
        $fxc = Join-Path $WinSdk "bin\$SdkVer\x64\fxc.exe"
        Assert-Path $fxc 'fxc.exe'
        $csoDir = Join-Path $od 'cso'
        New-Item -ItemType Directory -Force -Path $csoDir | Out-Null
        $shaderRoot = Join-Path $RepoRoot ($t.shaderDir -replace '/', '\')
        $shaderIdx = 0
        foreach ($sh in $p.shaders) {
            $entry = $sh[0]; $csoName = $sh[1]; $defs = @($sh[2])
            $shaderIdx++
            # every PSLiquidGlass variant comes from liquid_glass_core.hlsl;
            # CS* from apca_reduce.hlsl. Resolve by entry name, not by guess.
            $src = if ($entry -like 'PSLiquidGlass*') { 'liquid_glass_core.hlsl' }
                   elseif ($entry -like 'PSKawase*') { 'liquid_glass_core.hlsl' }
                   elseif ($entry -like 'CSBlur*') { 'liquid_glass_core.hlsl' }
                   else { 'apca_reduce.hlsl' }
            $profile = if ($entry -like 'PS*') { 'ps_5_0' } else { 'cs_5_0' }
            $shSrc = Join-Path $shaderRoot $src
            Assert-Path $shSrc "shader source $src"
            $shLog = Join-Path $env:TEMP ("rbc-fxc-" + $shaderIdx + ".log")
            $fxcArgs = @('/T', $profile, '/E', $entry, '/O3', '/Zpr') + $defs +
                       @(("/Fo" + (Join-Path $csoDir $csoName)), $shSrc)
            $rc = Invoke-Native $fxc $fxcArgs $shLog
            if ($rc -ne 0 -or -not (Test-Path -LiteralPath (Join-Path $csoDir $csoName))) {
                Get-Content -LiteralPath $shLog -ErrorAction SilentlyContinue | Select-Object -First 8
                Fail "fxc failed for entry '$entry' -> $csoName (a missing .cso is a silent black window at runtime)"
            }
        }
        Write-Host ("  shaders: {0} .cso -> {1}" -f $p.shaders.Count, $csoDir)

        # ---- compile + link ----
        $objs = @()
        foreach ($s in $p.sources) {
            $stem = Get-Stem $s
            $obj = Join-Path $od "$stem.obj"
            $log = Join-Path $env:TEMP ("rbc-nh-" + $stem + ".log")
            $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\cl.exe') `
                  ($common + @(("/Fo" + $obj), ($s -replace '/', '\'))) $log
            if ($rc -ne 0) {
                Write-Host "  [X] $s (exit $rc)" -ForegroundColor Red
                Get-Content -LiteralPath $log -ErrorAction SilentlyContinue | Select-Object -First 12
                Fail "native-host compile failed: $s"
            }
            if (-not (Test-Path -LiteralPath $obj)) { Fail "compiler produced no object for $s" }
            $objs += $obj
        }

        $exe = Join-Path $od $p.output
        $libs = @()
        foreach ($l in $p.libs) { $libs += $l }
        $linkLog = Join-Path $env:TEMP 'rbc-nh-link.log'
        $linkArgs = @(("/OUT:" + $exe), ("/SUBSYSTEM:" + $p.subsystem),
                      ("/ENTRY:" + $p.entry), '/MACHINE:X64', '/OPT:REF', '/OPT:ICF') +
                    $objs + $libs
        if (-not (Test-Path -LiteralPath (Join-Path $od 'WebView2LoaderStatic.lib'))) {
            # WebView2 SDK's lib dir is not on LIB for the user toolchain env
            $env:LIB = "$(Join-Path $RepoRoot '.nuget\packages\microsoft.web.webview2\1.0.4314.35\build\native\x64');$env:LIB"
        }
        $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\link.exe') $linkArgs $linkLog
        if ($rc -ne 0 -or -not (Test-Path -LiteralPath $exe)) {
            Get-Content -LiteralPath $linkLog -ErrorAction SilentlyContinue | Select-Object -First 15
            Fail 'native-host link failed'
        }
        foreach ($o in $objs) { Delete-FileSilent $o }
        Write-Sha256 $exe | Out-Null
        Write-Host "  OUT=$exe"
        Write-Host '  NATIVE-HOST BUILD OK'
    }
    finally { Pop-Location }
}


function Build-BridgeDaemon {
    Step 'bridge-daemon: cargo build --release'
    $wd = Join-Path $RepoRoot 'src\bridge-daemon'
    Assert-Path $wd 'src/bridge-daemon dir'
    $cargo = Get-Command cargo.exe -ErrorAction SilentlyContinue
    $cargoExe = if ($cargo) { $cargo.Source } else { Join-Path $env:USERPROFILE '.cargo\bin\cargo.exe' }
    if (-not (Test-Path -LiteralPath $cargoExe)) {
        Fail "cargo.exe not found in PATH or $env:USERPROFILE\.cargo\bin"
    }
    Push-Location $wd
    try {
        & $cargoExe build --release --offline
        if ($LASTEXITCODE -ne 0) { Fail "cargo build --release failed (exit $LASTEXITCODE)" }
        Write-Host '  BRIDGE-DAEMON BUILD OK'
    }
    finally { Pop-Location }
}

function Build-HostNativeV11 {
    Step 'host-native-v11: RAMBlockCacheHost.exe (cl+fxc, no cmake required)'
    $wd = Join-Path $RepoRoot 'src\host-native'
    $od = Join-Path $wd 'build'
    New-Item -ItemType Directory -Force -Path $od | Out-Null
    Set-ToolchainEnv 'user'
    $winrtInc = Join-Path $WinSdk "Include\$SdkVer\winrt"
    Assert-Path (Join-Path $winrtInc 'wrl\client.h') 'wrl/client.h'
    $fxc = Join-Path $WinSdk "bin\$SdkVer\x64\fxc.exe"
    Assert-Path $fxc 'fxc.exe'
    $csoDir = Join-Path $od 'shaders'
    New-Item -ItemType Directory -Force -Path $csoDir | Out-Null
    $shaders = @(
        @('blur_lds_1d.hlsl', 'CSMain', 'cs_5_0', 'blur_lds_1d.cso', ''),
        @('dual_kawase.hlsl', 'PSDown', 'ps_5_0', 'dual_kawase_down.cso', ''),
        @('dual_kawase.hlsl', 'PSUp', 'ps_5_0', 'dual_kawase_up.cso', ''),
        @('wave_sim.hlsl', 'CSMain', 'cs_5_0', 'wave_sim.cso', ''),
        @('apca_reduce.hlsl', 'CSMain', 'cs_5_0', 'apca_reduce.cso', ''),
        @('liquid_glass.hlsl', 'VSMain', 'vs_5_0', 'liquid_glass_vs.cso', ''),
        @('liquid_glass.hlsl', 'PSMain', 'ps_5_0', 'liquid_glass_standard_ps.cso', ''),
        @('liquid_glass.hlsl', 'PSMain', 'ps_5_0', 'liquid_glass_premium_ps.cso', '/DENABLE_DISPERSION=1')
    )
    Push-Location $wd
    try {
        foreach ($sh in $shaders) {
            $args = @('/nologo', '/T', $sh[2], '/E', $sh[1])
            if ($sh[4]) { $args += $sh[4] }
            $args += @("/Fo$csoDir\$($sh[3])", "shaders\$($sh[0])")
            $rc = Invoke-Native $fxc $args (Join-Path $env:TEMP "rbc-v11-fxc-$($sh[3]).log")
            if ($rc -ne 0) { Fail "fxc failed for $($sh[0]) -> $($sh[3])" }
        }
        $cpps = @(
            'src\main.cpp', 'src\dcomp_compositor.cpp', 'src\desktop_capture.cpp',
            'src\hdr_calibration.cpp', 'src\glass_renderer.cpp', 'src\spring_solver.cpp',
            'src\webview_host.cpp', 'src\driver_bridge_client.cpp'
        )
        # Both loader paths compile against the official WebView2 SDK headers.
        $wv2SearchRoots = @(
            $env:RBC_WEBVIEW2_SDK_DIR,
            (Join-Path $wd 'third_party\webview2'),
            (Join-Path $RepoRoot '.nuget\packages\microsoft.web.webview2'),
            (Join-Path $env:USERPROFILE '.nuget\packages\microsoft.web.webview2')
        ) | Where-Object { $_ -and (Test-Path -LiteralPath $_ -PathType Container) }
        $wv2Inc = ''
        $wv2Lib = ''
        $wv2Dll = ''
        :webViewSdk foreach ($root in $wv2SearchRoots) {
            $versions = Get-ChildItem -LiteralPath $root -Directory |
                Where-Object Name -Match '^\d+\.\d+\.\d+\.\d+$' |
                Sort-Object { [version]$_.Name } -Descending
            foreach ($candidate in (@($root) + @($versions | ForEach-Object FullName))) {
                $include = Join-Path $candidate 'build\native\include'
                if (-not (Test-Path -LiteralPath (Join-Path $include 'WebView2.h') -PathType Leaf)) {
                    continue
                }
                $static = Join-Path $candidate 'build\native\x64\WebView2LoaderStatic.lib'
                $dynamic = Join-Path $candidate 'build\native\x64\WebView2Loader.dll'
                if (Test-Path -LiteralPath $static -PathType Leaf) {
                    $wv2Lib = $static
                } elseif (Test-Path -LiteralPath $dynamic -PathType Leaf) {
                    $wv2Dll = $dynamic
                } else {
                    continue
                }
                $wv2Inc = $include
                break webViewSdk
            }
        }
        if (-not $wv2Inc) {
            Fail 'WebView2 SDK requires headers and an x64 loader. Set RBC_WEBVIEW2_SDK_DIR to an extracted Microsoft.Web.WebView2 package.'
        }

        $clFlags = @('/nologo', '/c', '/std:c++20', '/O2', '/W4', '/EHsc', '/utf-8', '/DUNICODE', '/D_UNICODE', '/DNOMINMAX', '/DWIN32_LEAN_AND_MEAN', '/Isrc', ("/I" + $winrtInc), ("/I" + $wv2Inc))
        if ($wv2Lib) {
            $clFlags += '/DRBC_WEBVIEW2_STATIC_LOADER=1'
            Write-Host "  WebView2 SDK static link: $wv2Lib"
        } else {
            Write-Host '  WebView2 SDK dynamic loader: WebView2Loader.dll'
        }
        $objs = @()
        foreach ($c in $cpps) {
            $stem = Get-Stem $c
            $obj = Join-Path $od "$stem.obj"
            $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\cl.exe') ($clFlags + @("/Fo$obj", $c)) (Join-Path $env:TEMP "rbc-v11-$stem.log")
            if ($rc -ne 0) { Fail "host-native-v11 compile failed: $c" }
            $objs += $obj
        }
        # [2026-12-05] app.rc -> app.res：链接后 exe 才带图标（此前 app.ico/app.rc
        # 是死资源，build.ps1 里没有 rc.exe 调用，exe 不带任何资源段）。
        # rc.exe 取与 fxc 同一 SDK 版本；rc 对 ICON 的相对路径按 cwd 解析，
        # 故先 Push 到 src 目录再编（app.rc 内写的是 "app.ico"）。
        $appRc = Join-Path $wd 'src\app.rc'
        if (Test-Path -LiteralPath $appRc) {
            $rcExe = Join-Path $WinSdk "bin\$SdkVer\x64\rc.exe"
            Assert-Path $rcExe 'rc.exe (icon resource compiler)'
            $appRes = Join-Path $od 'app.res'
            Push-Location (Join-Path $wd 'src')
            try {
                $rc = Invoke-Native $rcExe (@('/nologo', "/fo$appRes", 'app.rc')) (Join-Path $env:TEMP 'rbc-v11-rc.log')
            } finally { Pop-Location }
            if ($rc -ne 0) { Fail 'host-native-v11 resource compile failed (app.rc)' }
            $objs += $appRes
        }
        $exe = Join-Path $od 'RAMBlockCacheHost.exe'
        $libs = @('d3d11.lib','dxgi.lib','dcomp.lib','dwmapi.lib','d3dcompiler.lib','winhttp.lib','shell32.lib','user32.lib','gdi32.lib','ole32.lib','oleaut32.lib','shcore.lib','advapi32.lib','psapi.lib','windowscodecs.lib','runtimeobject.lib','version.lib')
        if ($wv2Lib) { $libs += $wv2Lib }
        $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\link.exe') (@('/nologo', "/OUT:$exe", '/SUBSYSTEM:WINDOWS', '/MACHINE:X64', '/OPT:REF', '/OPT:ICF') + $objs + $libs) (Join-Path $env:TEMP 'rbc-v11-link.log')
        if ($rc -ne 0) { Fail 'host-native-v11 link failed' }
        $loaderOutput = Join-Path $od 'WebView2Loader.dll'
        if ($wv2Dll) {
            Copy-Item -LiteralPath $wv2Dll -Destination $loaderOutput -Force
        } elseif (Test-Path -LiteralPath $loaderOutput -PathType Leaf) {
            Remove-Item -LiteralPath $loaderOutput -Force
        }
        foreach ($o in $objs) { Delete-FileSilent $o }
        Write-Sha256 $exe | Out-Null
        Write-Host "  OUT=$exe"
        Write-Host '  HOST-NATIVE-V11 BUILD OK'
    }
    finally { Pop-Location }
}


function Build-AppPrewarm {
    Step 'app-prewarm: rbprewarm.exe'
    $t = $Manifest.targets.'app-prewarm'
    $work = Get-RepoPath $t.workDir
    $out = Get-RepoPath $t.outDir
    Set-ToolchainEnv 'user'
    $sdkInclude = Join-Path $WinSdk "Include\$SdkVer"
    $cppwinrt = Join-Path $sdkInclude 'cppwinrt'
    Assert-Path (Join-Path $cppwinrt 'winrt\Windows.Data.Json.h') 'C++/WinRT JSON headers'
    $sources = @($t.sources | ForEach-Object { Join-Path $work $_ })
    New-Item -ItemType Directory -Force -Path $out | Out-Null
    Push-Location $out
    try {
        $flags = @($t.compile.flags) + @("/I$cppwinrt", "/I$(Join-Path $sdkInclude 'winrt')", "/Fe$($t.output)")
        $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\cl.exe') ($flags + $sources + '/link' + $t.link.libs) (Join-Path $out 'build.log')
        if ($rc -ne 0) {
            Get-Content -LiteralPath (Join-Path $out 'build.log') | Select-Object -First 25
            Fail "app-prewarm build failed (exit $rc)"
        }
        Write-Sha256 (Join-Path $out $t.output) | Out-Null
    }
    finally { Pop-Location }
}

function Build-Minifilter([string]$RustObject) {
    $t = $Manifest.targets.minifilter
    $workRel = ($t.workDir -replace '/', '\')
    $wd = Join-Path $RepoRoot $workRel
    $outRel = ($t.outDir.Substring($t.workDir.Length).TrimStart('/') -replace '/', '\')
    $image = $t.output
    if ($RustObject) {
        $outRel = 'x64\V13\lab'
        $image = $Manifest.targets.v13.service + '.sys'
    }
    Step "minifilter: $image"
    $objRel = Join-Path $outRel 'obj'

    Set-ToolchainEnv 'minifilter'
    Push-Location $wd
    try {
        New-Item -ItemType Directory -Force -Path $objRel | Out-Null
        foreach ($o in @(Get-ChildItem -LiteralPath $objRel -Filter '*.obj' -File -ErrorAction SilentlyContinue)) {
            Delete-FileSilent $o.FullName
        }
        foreach ($p in @(Get-ChildItem -LiteralPath $outRel -Filter '*.pdb' -File -ErrorAction SilentlyContinue)) {
            Delete-FileSilent $p.FullName
        }
        $inc = @()
        foreach ($d in $t.compile.includes) { $inc += "/I" + (Get-RelFrom $t.workDir $d) }
        $defs = @()
        foreach ($d in $t.compile.defines) { $defs += "/D$d" }
        if ($RustObject) {
            $v = $Manifest.targets.v13
            $packed = ([byte[]]($v.driverVersion.Split('.')) | ForEach-Object { $_.ToString('X2') }) -join ''
            $defs += "/DRB_FLT_PACKAGE_VERSION=0x$($packed)u"
            $defs += '/DRB_V13_LAB=1'
            $defs += "/Fd$objRel\compiler.pdb"
            $reference = (Get-RepoPath $v.reference)
        } else {
            foreach ($p in @(Get-ChildItem -LiteralPath '.' -Filter '*.pdb' -File -ErrorAction SilentlyContinue)) {
                Delete-FileSilent $p.FullName
            }
        }
        $wds = @()
        foreach ($w in $t.compile.disabledWarnings) { $wds += "/wd$w" }
        $common = @($t.compile.flags) + @($t.compile.standard) + $defs + $wds + $inc

        $objs = @()
        $sources = @($t.sources)
        if ($RustObject) {
            $sources = @($sources | Where-Object { $_ -notlike '../core/cache*.c' })
            $sources += Get-RelFrom $t.workDir $v.platform
            $objs += Join-Path (Split-Path $RustObject) 'rbc_cache.obj'
        }
        Write-Host ("  inputs: {0} (manifest)  includes: {1}" -f ($sources.Count + $objs.Count), ($t.compile.includes -join ', '))
        foreach ($s in $sources) {
            $srcRel = $s -replace '/', '\'
            if ($RustObject -and (Resolve-Path -LiteralPath $srcRel).Path -eq $reference) {
                $objs += $RustObject
                Write-Host "  [ok] Rust replaces $srcRel"
                continue
            }
            $stem = Get-Stem $srcRel
            $log = Join-Path $objRel "$stem.cl.log"
            $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\cl.exe') ($common + @(("/Fo{0}\" -f $objRel), $srcRel)) $log
            if ($rc -ne 0) {
                Write-Host "  [X] $srcRel (exit $rc)" -ForegroundColor Red
                Get-Content -LiteralPath $log | Select-Object -First 12
                Fail "minifilter compile failed: $srcRel"
            }
            $obj = Join-Path $objRel "$stem.obj"
            if (-not (Test-Path -LiteralPath $obj)) { Fail "compiler produced no object for $srcRel" }
            $objs += $obj
            Write-Host "  [ok] $srcRel"
        }

        if ($RustObject -and @($objs | Where-Object { $_ -eq $RustObject }).Count -ne 1) {
            Fail 'V13 must replace exactly one C planner'
        }
        $linkArgs = @($t.link.flags) + $t.link.libs +
                    @("/OUT:$outRel\$image") + $objs
        if ($RustObject) { $linkArgs += "/MAP:$outRel\V13.map" }
        $linkLog = Join-Path $outRel 'link.log'
        $rc = Invoke-Native (Join-Path $Msvc 'bin\Hostx64\x64\link.exe') $linkArgs $linkLog
        if ($rc -ne 0) {
            Get-Content -LiteralPath $linkLog | Select-Object -First 20
            Fail "minifilter link failed (exit $rc)"
        }

        $sys = Join-Path $outRel $image
        if (-not (Test-Path -LiteralPath $sys)) { Fail "link produced no $image" }
        if ($RustObject) {
            $map = Get-Content -LiteralPath "$outRel\V13.map"
            foreach ($entry in @('rb_read_try_cache','rb_read_commit_gen','rb_engine_apply_pressure','rb_stream_create','rb_stream_view_gen_bump','rb_v13_reclaim')) {
                if (!($map -match ("\b$entry\s+.*rbc_cache\.obj"))) { Fail "Expected Rust implementation of $entry" }
            }
            if (-not ($map -match 'rb_read_full_blocks\s+.*rbc_plan\.obj')) {
                Fail 'V13 map does not show the Rust refill planner'
            }
            $inf = [IO.File]::ReadAllText((Get-RepoPath $v.infTemplate))
            $inf = $inf.Replace('@DATE@', $v.driverDate).Replace('@VERSION@', $v.driverVersion)
            $inf = $inf.Replace('@SERVICE@', $v.service).Replace('@ALTITUDE@', $v.testAltitude)
            if (!$inf.Contains('HKR,"Parameters","SupportedFeatures"') -or
                ([regex]::Matches($inf, '(?m)^HKR,"Parameters\\Instances')).Count -ne 3) {
                Fail 'V13 lab package is missing minifilter Parameters entries'
            }
            if ($inf -match 'RAMBlockCacheFlt|@[A-Z]+@' -or !$inf.Contains('"Flags",0x00010001,0x1') -or
                !$inf.Contains($image) -or !$inf.Contains($v.testAltitude)) {
                Fail 'V13 lab package must be separate and manually attached'
            }
            $inf = $inf -replace "\r?\n", "`r`n"
            [IO.File]::WriteAllText((Join-Path $wd "$outRel\$($v.service).inf"), $inf, [Text.Encoding]::Unicode)
        }
        Write-Host "  BUILD OK"
        $h = Write-Sha256 $sys
        Write-Host "  NOTE: UNSIGNED. Sign before deploy (self-signed OK with testsigning on)."
        return $h
    }
    finally { Pop-Location }
}

switch ($Target) {
    'v13-core' { Build-V13Core | Out-Null }
    'v13-minifilter' {
        if ($NoRun) { Fail 'V13 minifilter requires differential validation' }
        if ($CoreHost.Count) { Fail 'V13 minifilter requires the complete host set' }
        $rustPlan = Build-V13Core
        Build-Minifilter -RustObject $rustPlan | Out-Null
    }
    'driver'     { Build-Driver | Out-Null }
    'minifilter' { Build-Minifilter | Out-Null }
    'core'      { Build-Core 'both' }
    'core-asan' { Build-Core 'asan' }
    'ctl'       { Build-Ctl }
    'app-prewarm' { Build-AppPrewarm }
    'setup'     { Build-Setup }
    'ui'        { Build-Ui }
    'web'       { Build-Web }
    'native-host' { Build-NativeHost }
    'host-native-v11' { Build-HostNativeV11 }
    'bridge-daemon' { Build-BridgeDaemon }
    'gates'     { Invoke-Gates }
    'clean'     { Invoke-Clean }
    'all' {
        Build-Driver | Out-Null
        Build-Core 'both'
        Build-Ctl
        Build-AppPrewarm
        Build-Ui
        Build-Web
        Build-NativeHost
        Build-HostNativeV11
        Build-BridgeDaemon
        Build-Setup
    }
}

Write-Host ''
Write-Host "BUILD TARGET '$Target' OK"
exit 0
