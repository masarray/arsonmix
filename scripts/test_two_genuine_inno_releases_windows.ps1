# SPDX-License-Identifier: AGPL-3.0-only
# Opt-in FAT ONLY: two genuine historical ArSonMix releases, update,
# rollback, user-data retention. Not used by the low-cost PR smoke path.
# This requires a disposable GitHub Windows runner, NEVER a user PC.
param([string]$CandidateInstaller="",[string]$CandidateSource="",[switch]$M9Beta,[switch]$QualificationOnly,[switch]$WebViewBeta,[switch]$NativeSvgPreview,[string]$NativeEvidenceDir="")
Set-StrictMode -Version Latest
$ErrorActionPreference='Stop'
if($env:GITHUB_ACTIONS -cne 'true' -or
   $env:RUNNER_OS -cne 'Windows' -or
   [string]::IsNullOrWhiteSpace($env:RUNNER_TEMP)) {
    throw 'REAL_RELEASE_FAT_REQUIRES_DISPOSABLE_GITHUB_WINDOWS_RUNNER'
}
[Net.ServicePointManager]::SecurityProtocol=[Net.SecurityProtocolType]::Tls12
# Release metadata is an API request, not a public asset download. Anonymous
# GitHub Windows runner IPs can exhaust the unauthenticated 60/hour quota
# even when every CTest, EXE, ZIP and Inno installer gate has passed.
# Use ONLY the scoped, masked, read-only Actions token for metadata.
# Absence of credentials is a hard failure, not permission to skip FAT.
if([string]::IsNullOrWhiteSpace($env:GITHUB_TOKEN)) {
    throw 'GENUINE_RELEASE_METADATA_AUTH_REQUIRED'
}
$releaseHeaders=@{
    'User-Agent'='ArSonMix-GenuineFAT/1'
    Accept='application/vnd.github+json'
    'X-GitHub-Api-Version'='2022-11-28'
    Authorization="Bearer $env:GITHUB_TOKEN"
}
$repo='masarray/arsonmix'
$bridge=[bool]$CandidateInstaller
$candidateTag=if($M9Beta){'v0.5.0-beta.1'}else{'v0.5.0-alpha.34'}
$candidateRef="releases/alpha/$candidateTag"
$candidateLabel=$candidateTag
$nativeBeta8=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta8'
$nativeBeta9=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta9'
$nativeBeta10=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta10'
$nativeBeta11=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta11'
$nativeBeta12=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta12'
$nativeBeta13=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta13'
$nativeBeta14=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta14'
$nativeBeta15=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta15'
$nativeBeta16=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta16'
$nativeBeta18=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta18'
$nativeBeta19=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta19'
$nativeBeta20=$NativeSvgPreview -and $env:GITHUB_HEAD_REF -ceq 'qualification/native-windows-beta20'
if($WebViewBeta){
    if($M9Beta -or $QualificationOnly -or $env:ARMIX_RELEASE_TAG -cnotin @('v0.5.0-beta.2','v0.5.0-beta.3')){
        throw 'WebView Beta migration requires the exact official profile'
    }
    $candidateTag=$env:ARMIX_RELEASE_TAG
    $candidateRef="releases/alpha/$candidateTag"
    $candidateLabel=$candidateTag
}
if($QualificationOnly){
    if(-not $M9Beta -or $env:ARMIX_RELEASE_TAG){
        throw 'Qualification-only mode requires an untagged M9 candidate'
    }
    $candidateRef='qualification/m9-beta-windows-rc'
    $candidateLabel='untagged M9 Windows qualification'
}
if($NativeSvgPreview) {
    if($M9Beta -or $QualificationOnly -or $WebViewBeta -or $env:ARMIX_RELEASE_TAG -or
       $env:GITHUB_EVENT_NAME -cne 'pull_request' -or
       ($env:GITHUB_HEAD_REF -cne 'feature/native-svg-mixer-visual-parity' -and
        -not ($env:ARMIX_NATIVE_BETA7_RC -ceq 'true' -and $env:GITHUB_BASE_REF -ceq 'main' -and
              $env:GITHUB_HEAD_REF -cmatch '^qualification/native-windows-beta([789]|10|11|12|13|14|15|16|18|19|20)$' -and
              $env:ARMIX_NATIVE_RC_VERSION -ceq ('0.5.0-beta.' + ($env:GITHUB_HEAD_REF -creplace '^qualification/native-windows-beta','')))) -or
       [string]::IsNullOrWhiteSpace($NativeEvidenceDir)) {
        throw 'Native migration requires private, exact-source PR qualification'
    }
}
if($bridge -or $CandidateSource -or $M9Beta -or $WebViewBeta -or $NativeSvgPreview){
    $exactCandidate=if($NativeSvgPreview){
        (git rev-parse HEAD).Trim() -ceq $CandidateSource
    }else{
        $CandidateSource -ceq $env:GITHUB_SHA -and $env:GITHUB_REF_NAME -ceq $candidateRef
    }
    if(-not $bridge -or $CandidateSource -cnotmatch '^[a-f0-9]{40}$' -or
       -not $exactCandidate -or
       $env:GITHUB_REPOSITORY -cne $repo){
        throw 'Exact ArSonMix release source required for installer migration FAT'
    }
    $CandidateInstaller=(Resolve-Path -LiteralPath $CandidateInstaller).Path
    $candidateReceipt=Get-Content -LiteralPath (Join-Path (Split-Path -Parent $CandidateInstaller) 'INSTALLER_PROVENANCE.json') -Raw | ConvertFrom-Json
    if($candidateReceipt.sourceCommit -cne $CandidateSource -or
       $candidateReceipt.installerSha256 -cne (Get-FileHash -LiteralPath $CandidateInstaller -Algorithm SHA256).Hash.ToLowerInvariant()){
        throw 'Candidate installer differs from its verified receipt'
    }
    if($NativeSvgPreview -and (
       $candidateReceipt.certification -cne 'NATIVE_SVG_PRIVATE_PREVIEW__NOT_PUBLIC_FAT' -or
       ($env:ARMIX_NATIVE_BETA7_RC -ceq 'true' -and $candidateReceipt.appVersion -cne $env:ARMIX_NATIVE_RC_VERSION) -or
       $candidateReceipt.guiStartup -cne 'NATIVE_JUCE_PRIMARY_READY_NO_AUDIO' -or
       $candidateReceipt.browserRuntimeInstall -cne 'VERIFIED_EXACT_CEF_HASHES_FRESH_AND_UPGRADE')){
        throw 'Candidate is not a verified Native SVG offline preview'
    }
}
if($nativeBeta20){
    # Only the exact published standard-CEF Beta.19 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=53101048783;head='5c51b07dce4b6f45a93a5782af2c9414f349e56c';branch='qualification/beta19-runtime-f84d895-av';path='.github/workflows/beta19-runtime-av.yml';job=164433905123;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=53103568126;head='0c4d3d620cb997e04eb1e96c0eb6e1e4ac7c920c';branch='qualification/beta19-app-f84d895-av';path='.github/workflows/beta19-app-av.yml';job=164441669026;name='Verify immutable input beta19-app (windows-11-arm)'},
        @{run=53103940139;head='0bfb4ef7243fd7bbaa89ec7066a7bc92cf9bedfd';branch='qualification/beta19-setup-f84d895-av';path='.github/workflows/beta19-setup-av.yml';job=164442844002;name='Verify immutable input beta19-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA20_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta19){
    # Only the exact published standard-CEF Beta.18 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=52273891337;head='e4644bc0cc645467f9feb83131a1d47e9c820dea';branch='qualification/beta18-runtime-e69d917-av';path='.github/workflows/beta18-runtime-av.yml';job=161657274789;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=52276728349;head='c7c2337d78d1f60bfdb0eb1964f7259ee14e40ef';branch='qualification/beta18-app-e69d917-av';path='.github/workflows/beta18-app-av.yml';job=161666708916;name='Verify immutable input beta18-app (windows-11-arm)'},
        @{run=52277623564;head='bf1950ae2d37bc8dd8518029511fa99f1e52ee08';branch='qualification/beta18-setup-e69d917-av';path='.github/workflows/beta18-setup-av.yml';job=161669694813;name='Verify immutable input beta18-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA19_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta18){
    # Only the exact published standard-CEF Beta.16 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=52212344031;head='d26f930357388b69edf99273fb278b3d297ef0ac';branch='qualification/beta16-runtime-9f619e1-av';path='.github/workflows/beta16-runtime-av.yml';job=161458941814;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=52213338068;head='70922a76b0b1dc5346fbc927db12188f63cdebb0';branch='qualification/beta16-app-9f619e1-av';path='.github/workflows/beta16-app-av.yml';job=161462125599;name='Verify immutable input beta16-app (windows-11-arm)'},
        @{run=52214291609;head='9a82e85e5d35ec6ee552248d086c27bf9c4f121a';branch='qualification/beta16-setup-9f619e1-av';path='.github/workflows/beta16-setup-av.yml';job=161465154490;name='Verify immutable input beta16-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA18_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta16){
    # Only the exact published standard-CEF Beta.15 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=52014341307;head='95567ba42e712d0c08f76497e30b2395b1081db1';branch='qualification/beta15-runtime-c7d70b4-av';path='.github/workflows/beta15-runtime-av.yml';job=160823783884;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=52016181227;head='da47b6511ff5da72ebe302e2920e5cb3bd05f3b9';branch='qualification/beta15-app-c7d70b4-av';path='.github/workflows/beta15-app-av.yml';job=160829642763;name='Verify immutable input beta15-app (windows-11-arm)'},
        @{run=52016178062;head='7e565c1c23f6749ed79b11634c01264647c133e7';branch='qualification/beta15-setup-c7d70b4-av';path='.github/workflows/beta15-setup-av.yml';job=160829633291;name='Verify immutable input beta15-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA16_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta15){
    # Only the exact published standard-CEF Beta.14 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=51791202295;head='976dac1bf91c434f6d69756b78adc875a55fabf9';branch='qualification/beta14-runtime-143f15f-av';path='.github/workflows/beta14-runtime-av.yml';job=160112741554;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=51793428255;head='b15c0aec9dcb9831a42f903928c87fca8b91c8b4';branch='qualification/beta14-app-143f15f-av';path='.github/workflows/beta14-app-av.yml';job=160119848929;name='Verify immutable input beta14-app (windows-11-arm)'},
        @{run=51793768802;head='feed3962d843f54dd6d373fe3d3914436a97ab97';branch='qualification/beta14-setup-143f15f-av';path='.github/workflows/beta14-setup-av.yml';job=160120949411;name='Verify immutable input beta14-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA15_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta14){
    # Only the exact published standard-CEF Beta.13 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=51613947167;head='e3b99c0972d2a3be2730c7784b593536cf758ca1';branch='qualification/beta13-runtime-2e0d62c-av';path='.github/workflows/beta13-runtime-av.yml';job=159532859758;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=51615113665;head='61ccb45b5076ea72d5f58554f0e047d5e6d367d7';branch='qualification/beta13-app-av';path='.github/workflows/beta13-app-av.yml';job=159536807206;name='Verify immutable input beta13-app (windows-11-arm)'},
        @{run=51616024078;head='ef6477b15eb3930bd86a122b883dda0e9fac5e1d';branch='qualification/beta13-setup-av';path='.github/workflows/beta13-setup-av.yml';job=159539816451;name='Verify immutable input beta13-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA14_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta13){
    # Only the exact published standard-CEF Beta.12 is the migration input.
    # Its independent runtime/app/Setup audits preceded the actual publication.
    $audits=@(
        @{run=51280980975;head='0d8d72cf689ed3f36a1fe6ad539d4f3e59744e69';branch='qualification/standard-cef-candidate-av';path='.github/workflows/standard-cef-candidate-av.yml';job=158408301693;name='Verify and scan standard CEF candidate runtime (windows-11-arm)'},
        @{run=51281391148;head='00ed12eb14e836352dd2cbcabe36b8b589c3f3b3';branch='qualification/standard-release-input-av';path='.github/workflows/standard-release-input-av.yml';job=158409694305;name='Verify immutable input beta12-app (windows-11-arm)'},
        @{run=51284803142;head='0094c2223c0a5f40ff6b7a0218f3808d9bec870d';branch='qualification/standard-release-input-av';path='.github/workflows/standard-release-input-av.yml';job=158420993074;name='Verify immutable input beta12-setup (windows-11-arm)'}
    )
    foreach($expected in $audits){
        $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)" -Headers $releaseHeaders -TimeoutSec 45
        $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/$($expected.run)/jobs" -Headers $releaseHeaders -TimeoutSec 45
        if($audit.repository.full_name -cne $repo -or $audit.head_sha -cne $expected.head -or
           $audit.head_branch -cne $expected.branch -or $audit.path -cne $expected.path -or
           $audit.event -cne 'push' -or $audit.conclusion -cne 'success' -or
           $jobs.total_count -ne 1 -or @($jobs.jobs | Where-Object {
               $_.id -eq $expected.job -and $_.name -ceq $expected.name -and $_.conclusion -ceq 'success'
           }).Count -ne 1){throw 'BETA13_BASELINE_SECURITY_QUALIFICATION_REQUIRED'}
    }
}
if($nativeBeta12){
    # No execution of held Beta.10/11. Independently scan authentic Beta.9
    # runtime, application and exact official Setup before using its migration baseline.
    $audit=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/51274164382" -Headers $releaseHeaders -TimeoutSec 45
    $jobs=Invoke-RestMethod -Uri "https://api.github.com/repos/$repo/actions/runs/51274164382/jobs" -Headers $releaseHeaders -TimeoutSec 45
    if($audit.head_sha -cne '4000f974f8fe3a0f97446b52001a1f1829cc2110' -or $audit.conclusion -cne 'success' -or
       $jobs.total_count -ne 3 -or @($jobs.jobs | Where-Object { $_.conclusion -cne 'success' }).Count -ne 0){
        throw 'STANDARD_CEF_BASELINE_SECURITY_QUALIFICATION_REQUIRED'
    }
    foreach($kind in @('migration-runtime','migration-app','migration-setup')){
        if(@($jobs.jobs | Where-Object { $_.name -eq "Verify immutable input $kind (windows-11-arm)" }).Count -ne 1){throw 'BASELINE_SECURITY_RECEIPT_MISSING'}
    }
}
$matrix=@(
    @{tag='v0.5.0-alpha.4';sha='7447d82e84a52e583c7e4c30b9a7bbcded1abd11'},
    @{tag='v0.5.0-alpha.5';sha='d7cf109ad1d45f0666431ce748d72572dd49facc'}
)
if($NativeSvgPreview){
    $matrix=@(@{
        tag='v0.5.0-beta.6'
        sha='b12142f5a624602f5425817a5aa738a211a340bc'
        installerSha='5a3e080ad170a88a7c3cf96a1fd713f6e872fc595d53a89ad007650e3667be66'
    })
    if($nativeBeta11){
        $matrix=@(@{
            tag='v0.5.0-beta.10'
            sha='a09af5e4a34ecaecb6b2c5d4e83d942b65e48799'
            installerSha='3db147883a0fdfb53720fe4a73ded6af84d93cd5d229016ba10957c00a5f36b6'
        })
    }elseif($nativeBeta20){
        $matrix=@(@{
            tag='v0.5.0-beta.19'
            sha='f84d8953051905c51b3686507a317512fe02f84f'
            installerSha='db43f944e24be6a0285aded4bcb2ea5fe15806eb853f484aaf314c96931770bc'
        })
    }elseif($nativeBeta19){
        $matrix=@(@{
            tag='v0.5.0-beta.18'
            sha='e69d917573330e4532c0375e8d79beec0e539538'
            installerSha='f616d9eba73d0399a98cad716a883a21af2569e32c6787fe96afa8e28675e62f'
        })
    }elseif($nativeBeta18){
        $matrix=@(@{
            tag='v0.5.0-beta.16'
            sha='9f619e1419e548d98a4c67534086774663fbe596'
            installerSha='1cb305762221574ac5d38d6b351a3e8d64de97988695251b34423393d364dec5'
        })
    }elseif($nativeBeta16){
        $matrix=@(@{
            tag='v0.5.0-beta.15'
            sha='c7d70b4048f4ffa1593d8ea7e1d25306e463248d'
            installerSha='e849eb69701c45be1ef50ca0db60e0270e3ca4e63fe286fe49628b6a82f24807'
        })
    }elseif($nativeBeta15){
        $matrix=@(@{
            tag='v0.5.0-beta.14'
            sha='143f15feff70b3a5f2502fc5002f3ea939635e61'
            installerSha='24542d6c660c3eee1098cc074ef4706a1bac02f0f8f38c5631631f2409c7bf01'
        })
    }elseif($nativeBeta14){
        $matrix=@(@{
            tag='v0.5.0-beta.13'
            sha='2e0d62ca45c9504869dda0e2594fceca7ba07d61'
            installerSha='4350b8beaffb38e4101d34723812a5cf0872205505ebe5cdab1b5e4a60bad1e9'
        })
    }elseif($nativeBeta13){
        $matrix=@(@{
            tag='v0.5.0-beta.12'
            sha='a934dbc0c5021a3c2cef1bb799b4a9cf3ec6d5b6'
            installerSha='06ca42a0eca4db8eb4f49f424984e705fcab0f000297414a94b7ee5d53f8b50e'
        })
    }elseif($nativeBeta12){
        $matrix=@(@{
            tag='v0.5.0-beta.9'
            sha='75619118d4d474f488513c0a32f212b9661bf278'
            installerSha='724fd87562e18827b6bab02b7bfe50b7d4dd3f0ed4da47cb0e24c5951f6a977e'
        })
    }elseif($nativeBeta10){
        $matrix=@(@{
            tag='v0.5.0-beta.9'
            sha='75619118d4d474f488513c0a32f212b9661bf278'
            installerSha='724fd87562e18827b6bab02b7bfe50b7d4dd3f0ed4da47cb0e24c5951f6a977e'
        })
    }elseif($nativeBeta9){
        $matrix=@(@{
            tag='v0.5.0-beta.8'
            sha='73bf4fafe67c4d51a89259c2a6efad0b3c483ff2'
            installerSha='729309276486884e54ac3481b3b49bf2f6718c3246fc8eb5aec91f1bfcf493f5'
        })
    }elseif($nativeBeta8){
        $matrix=@(@{
            tag='v0.5.0-beta.7'
            sha='6bd288539a928b919f3eeb5cbf06ee0865490bca'
            installerSha='9f851252466b5bdd96c0fbaef2743ee2e6f627ecb8b0ccdf31b6c109a134e64b'
        })
    }
}elseif($WebViewBeta){
    if(('v'+$candidateReceipt.appVersion) -cne $candidateTag){throw 'WebView installer version mismatch'}
    if($candidateTag -ceq 'v0.5.0-beta.3'){
        $matrix=@(@{tag='v0.5.0-beta.2';sha='b3cbfb933b8225bc44f6a6e46942835381ac6d20'})
    }else{
        $matrix=@(@{tag='v0.5.0-beta.1';sha='403ec857ebc080299a4d43a591425f0b36fa28bd'})
    }
}elseif($M9Beta){
    # The bridge that actually recognizes Betas. Keep the verified source
    # digest pinned even when a newer release appears in the public feed.
    $matrix=@(@{tag='v0.5.0-alpha.34';sha='58188e19ea63894cc78ead0b3be1539c59be418f'})
}elseif($bridge){
    $matrix=@(@{tag='v0.5.0-alpha.33';sha='213d2a4b861cd592c41c3ce6a4b318bf347b9e7b'})
}
$root=Join-Path $env:RUNNER_TEMP ('arsonmix-genuine-upgrade-'+[guid]::NewGuid().ToString('N'))
$packages=Join-Path $root 'packages'
$install=Join-Path $root 'installed'
$studio=if($bridge){Join-Path $env:APPDATA 'AR-MIX-Studio'}else{Join-Path $root 'private-Studio'}
[IO.Directory]::CreateDirectory($packages) | Out-Null
[IO.Directory]::CreateDirectory($install) | Out-Null
[IO.Directory]::CreateDirectory($studio) | Out-Null
$sentinelName=if($bridge){'proof-user-session-'+[guid]::NewGuid().ToString('N')+'.smix'}else{'proof-user-session.smix'}
$sentinel=Join-Path $studio $sentinelName
$installSentinel=Join-Path $install 'USER_PRESERVE_ME.txt'
[IO.File]::WriteAllText($sentinel,'real-release-upgrade-and-rollback')
[IO.File]::WriteAllText($installSentinel,'first-party-unrecognized-user-file')
function Assert-True([bool]$ok,[string]$message) {
    if(-not $ok){throw $message}
}
function Release-Asset([object]$release,[string]$name) {
    $found=@($release.assets | Where-Object {
        $_.name -ceq $name -and $_.state -ceq 'uploaded' -and
        $_.digest -cmatch '^sha256:[a-f0-9]{64}$' -and
        $_.browser_download_url -ceq ("https://github.com/$repo/releases/download/$($release.tag_name)/$name")
    })
    Assert-True ($found.Count -eq 1) "Published release lacks a unique verified $name"
    return $found[0]
}
function Fetch-Verified([object]$asset,[string]$destination) {
    $size=[int64]$asset.size
    Assert-True ($size -ge 1 -and $size -le 209715200) "Unsafe published artifact size"
    $url=[uri]$asset.browser_download_url
    Assert-True ($url.Scheme -ceq 'https' -and $url.Host -ceq 'github.com') "Unexpected source hostname"
    Invoke-WebRequest -Uri $url -OutFile $destination -TimeoutSec 180 -MaximumRedirection 5
    Assert-True ((Get-Item -LiteralPath $destination).Length -eq $size) "Downloaded asset truncated"
    $hash=(Get-FileHash -LiteralPath $destination -Algorithm SHA256).Hash.ToLowerInvariant()
    Assert-True ($hash -ceq ([string]$asset.digest).Substring(7)) "Downloaded asset SHA256 mismatch"
}
function Run-Silent([string]$installer,[string]$label) {
    Assert-True (Test-Path -LiteralPath $installer) "Missing $label installer"
    $arguments=@('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART','/CURRENTUSER',
                 '/NOCLOSEAPPLICATIONS',('/DIR="'+$install+'"'))
    $p=Start-Process -FilePath $installer -ArgumentList $arguments -Wait -PassThru
    try {
        Assert-True ($p.ExitCode -eq 0) "$label installation failed with $($p.ExitCode)"
    } finally {$p.Dispose()}
}
function Verify-Installed([string]$sha,[string]$label) {
    $exe=Join-Path $install 'ArSonMix.exe'
    $manifest=Join-Path $install 'BUILD_PROVENANCE.json'
    Assert-True ((Test-Path -LiteralPath $exe) -and (Test-Path -LiteralPath $manifest)) "$label missing native PE/manifest"
    $proof=Get-Content -LiteralPath $manifest -Raw | ConvertFrom-Json
    Assert-True ($proof.sourceCommit -ceq $sha) "$label wrong installed source commit"
    Assert-True ([string]$proof.exeSha256 -cmatch '^[a-f0-9]{64}$') "$label invalid EXE digest"
    Assert-True ((Get-Item -LiteralPath $exe).Length -eq [int64]$proof.guiExeBytes) "$label EXE size mismatch"
    Assert-True ((Get-FileHash -LiteralPath $exe -Algorithm SHA256).Hash.ToLowerInvariant() -ceq $proof.exeSha256) "$label EXE hash mismatch"
    Assert-True ((Get-Content -LiteralPath $sentinel -Raw) -ceq 'real-release-upgrade-and-rollback') "$label private .smix changed"
    Assert-True ((Get-Content -LiteralPath $installSentinel -Raw) -ceq 'first-party-unrecognized-user-file') "$label install-local user file deleted"
}
function Verify-InstalledBrowserRuntime([string]$sha,[string]$label,[switch]$CurrentNativeSdk) {
    $sdkMode=@()
    if($CurrentNativeSdk){$sdkMode=@('--native-sdk')}
    & python scripts/verify_browser_runtime_tree.py --root $install --sha $sha @sdkMode
    if($LASTEXITCODE -ne 0){throw "$label installed BrowserRuntime does not match its source"}
}
$downloaded=@()
try {
    foreach($item in $matrix) {
        $tag=$item.tag
        $uri="https://api.github.com/repos/$repo/releases/tags/$tag"
        $release=Invoke-RestMethod -Uri $uri -Headers $releaseHeaders -TimeoutSec 45
        Assert-True (-not $release.draft -and $release.tag_name -ceq $tag -and
                     $release.target_commitish -ceq $item.sha) "Unexpected historical published release identity"
        $name="ArSonMix-$tag-Windows-x64-Setup.exe"
        $installerAsset=Release-Asset $release $name
        $proofAsset=Release-Asset $release 'INSTALLER_PROVENANCE.json'
        $sumAsset=Release-Asset $release 'SHA256SUMS.txt'
        $dir=Join-Path $packages $tag
        [IO.Directory]::CreateDirectory($dir) | Out-Null
        $installer=Join-Path $dir $name
        $proofFile=Join-Path $dir 'INSTALLER_PROVENANCE.json'
        $sums=Join-Path $dir 'SHA256SUMS.txt'
        Fetch-Verified $proofAsset $proofFile
        Fetch-Verified $sumAsset $sums
        $proof=Get-Content -LiteralPath $proofFile -Raw | ConvertFrom-Json
        $digest=([string]$installerAsset.digest).Substring(7)
        if($NativeSvgPreview){
            Assert-True ($digest -ceq $item.installerSha) 'Official installer differs from pinned release'
        }
        Assert-True ($proof.sourceCommit -ceq $item.sha -and
                     $proof.installerSha256 -ceq $digest) "Release installer provenance disagrees with official SHA"
        $line=$digest+'  '+$name
        Assert-True (@(Get-Content -LiteralPath $sums | Where-Object {$_ -ceq $line}).Count -eq 1) "Published release SHA256SUMS mismatch"
        Fetch-Verified $installerAsset $installer
        if($bridge){
            if($nativeBeta11 -and $tag -ceq 'v0.5.0-beta.10'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta10-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta20 -and $tag -ceq 'v0.5.0-beta.19'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta19-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta19 -and $tag -ceq 'v0.5.0-beta.18'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta18-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta18 -and $tag -ceq 'v0.5.0-beta.16'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta16-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta16 -and $tag -ceq 'v0.5.0-beta.15'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta15-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta15 -and $tag -ceq 'v0.5.0-beta.14'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta14-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta14 -and $tag -ceq 'v0.5.0-beta.13'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta13-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta13 -and $tag -ceq 'v0.5.0-beta.12'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta12-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta12 -and $tag -ceq 'v0.5.0-beta.9'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta9-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta10 -and $tag -ceq 'v0.5.0-beta.9'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta9-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta9 -and $tag -ceq 'v0.5.0-beta.8'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta8-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }elseif($nativeBeta8 -and $tag -ceq 'v0.5.0-beta.7'){
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/native-beta7-promotion-preflight.yml' --source-ref 'refs/heads/main' --predicate-type 'https://github.com/masarray/arsonmix/vocab/native-release-custody/v1' --deny-self-hosted-runners
            }else{
                & gh attestation verify $installer --repo $repo --signer-workflow 'masarray/arsonmix/.github/workflows/alpha-preview-publish.yml' --source-ref "refs/heads/releases/alpha/$tag" --source-digest $item.sha --signer-digest $item.sha --deny-self-hosted-runners
            }
            if($LASTEXITCODE -ne 0){throw "Published $tag attestation failed; did not run installer"}
        }
        $downloaded+=@{sha=$item.sha;tag=$tag;installer=$installer}
    }
    if($NativeSvgPreview){
        $baseline=$downloaded[0]
        $previous=if($nativeBeta11){'Beta.10'}elseif($nativeBeta20){'Beta.19'}elseif($nativeBeta19){'Beta.18'}elseif($nativeBeta18){'Beta.16'}elseif($nativeBeta16){'Beta.15'}elseif($nativeBeta15){'Beta.14'}elseif($nativeBeta14){'Beta.13'}elseif($nativeBeta13){'Beta.12'}elseif($nativeBeta12){'Beta.9'}elseif($nativeBeta10){'Beta.9'}elseif($nativeBeta9){'Beta.8'}elseif($nativeBeta8){'Beta.7'}else{'Beta.6'}
        Run-Silent $baseline.installer "$previous baseline"
        Verify-Installed $baseline.sha "$previous baseline"
        Verify-InstalledBrowserRuntime $baseline.sha "$previous baseline" -CurrentNativeSdk:($nativeBeta13 -or $nativeBeta14 -or $nativeBeta15 -or $nativeBeta16 -or $nativeBeta18 -or $nativeBeta19 -or $nativeBeta20)
        Run-Silent $CandidateInstaller 'Native in-place upgrade'
        Verify-Installed $CandidateSource 'Native in-place upgrade'
        Verify-InstalledBrowserRuntime $CandidateSource 'Native in-place upgrade' -CurrentNativeSdk
        & ./scripts/verify_native_mixer_primary_startup.ps1 -OutputDir $install `
            -EvidenceDir (Join-Path $NativeEvidenceDir 'native-startup') -ExpectedSha $CandidateSource -NativeSvgField -InstalledLayout
        if(-not $?){throw "Native GUI failed after authentic $previous upgrade"}
        # Native adds runtime notices/files the immutable Beta.6 Setup does not own.
        # Use the normal per-user uninstaller, not a test-only folder deletion.
        $nativeUninstaller=Join-Path $install 'unins000.exe'
        Assert-True (Test-Path -LiteralPath $nativeUninstaller -PathType Leaf) 'Native uninstaller missing'
        $u=Start-Process -FilePath $nativeUninstaller -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART') -Wait -PassThru
        try {Assert-True ($u.ExitCode -eq 0) 'Native uninstall failed during manual rollback'} finally {$u.Dispose()}
        Assert-True (Test-Path -LiteralPath $sentinel -PathType Leaf) 'Native uninstall removed private .smix'
        Assert-True (Test-Path -LiteralPath $installSentinel -PathType Leaf) 'Native uninstall removed unknown user file'
        Assert-True (-not (Test-Path -LiteralPath (Join-Path $install 'ArSonMix.exe'))) 'Native executable remains after uninstall'
        Run-Silent $baseline.installer "$previous manual rollback"
        Verify-Installed $baseline.sha "$previous manual rollback"
        Verify-InstalledBrowserRuntime $baseline.sha "$previous manual rollback" -CurrentNativeSdk:($nativeBeta13 -or $nativeBeta14 -or $nativeBeta15 -or $nativeBeta16 -or $nativeBeta18 -or $nativeBeta19 -or $nativeBeta20)
        New-Item -ItemType Directory -Force -Path $NativeEvidenceDir | Out-Null
        [ordered]@{
            schema='arsonmix.native-installer-migration.v1'
            baselineTag=$baseline.tag
            baselineSourceCommit=$baseline.sha
            baselineInstallerSha256=$matrix[0].installerSha
            candidateSourceCommit=$CandidateSource
            candidateInstallerSha256=$candidateReceipt.installerSha256
            installedNativeGui='READY_NO_AUDIO'
            preservedUserFiles=$true
            manualRollback=$true
            manualRollbackMethod=if($nativeBeta11){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA10'}elseif($nativeBeta20){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA19'}elseif($nativeBeta19){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA18'}elseif($nativeBeta18){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA16'}elseif($nativeBeta16){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA15'}elseif($nativeBeta15){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA14'}elseif($nativeBeta14){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA13'}elseif($nativeBeta13){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA12'}elseif($nativeBeta12){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA9'}elseif($nativeBeta10){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA9'}elseif($nativeBeta9){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA8'}elseif($nativeBeta8){'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA7'}else{'UNINSTALL_NATIVE_REINSTALL_OFFICIAL_BETA6'}
            automaticRollback='NOT_TESTED'
            hardwareFat='PENDING'
            publicRelease=$false
        } | ConvertTo-Json -Depth 4 | Set-Content -LiteralPath (Join-Path $NativeEvidenceDir 'NATIVE_INSTALLER_MIGRATION.json') -Encoding utf8
        Write-Host ('NATIVE_AUTHENTIC_'+$previous.Replace('.','').ToUpperInvariant()+'_UPGRADE_AND_MANUAL_ROLLBACK_PASS')
        return
    }
    if($bridge){
        $baselineTag=$downloaded[0].tag
        Run-Silent $downloaded[0].installer "$baselineTag initial"
        Verify-Installed $downloaded[0].sha "$baselineTag initial"
        Run-Silent $CandidateInstaller "$candidateLabel upgrade"
        Verify-Installed $CandidateSource "$candidateLabel upgrade"
        $installedUpdater=Join-Path $install 'ArSonMixAutoUpdate.ps1'
        if((Get-FileHash -LiteralPath $installedUpdater -Algorithm SHA256).Hash -cne
           (Get-FileHash -LiteralPath 'installer/ArSonMixAutoUpdate.ps1' -Algorithm SHA256).Hash){
            throw 'Installed updater differs from the candidate source'
        }
        $policy=& powershell.exe -NoLogo -NoProfile -NonInteractive -ExecutionPolicy Bypass -File $installedUpdater -PolicySelfTest
        $policy | Write-Host
        if($LASTEXITCODE -ne 0 -or $policy -notcontains 'ARSONMIX_UNIFIED_UPDATE_POLICY_PASS'){
            throw 'Installed candidate updater policy failed'
        }
        if($WebViewBeta){if($candidateTag -ceq 'v0.5.0-beta.3'){Write-Host 'WEBVIEW_GENUINE_BETA2_UPGRADE_PASS'}else{Write-Host 'WEBVIEW_GENUINE_BETA1_UPGRADE_PASS'}}
        elseif($M9Beta){Write-Host 'M9_GENUINE_34_UPGRADE_PASS'}
        else{Write-Host 'ALPHA_BRIDGE_GENUINE_33_UPGRADE_PASS'}
        Run-Silent $downloaded[0].installer "$baselineTag rollback"
        Verify-Installed $downloaded[0].sha "$baselineTag rollback"
        if($WebViewBeta){if($candidateTag -ceq 'v0.5.0-beta.3'){Write-Host 'WEBVIEW_GENUINE_BETA2_ROLLBACK_PASS'}else{Write-Host 'WEBVIEW_GENUINE_BETA1_ROLLBACK_PASS'}}
        elseif($M9Beta){Write-Host 'M9_GENUINE_34_ROLLBACK_PASS'}
        else{Write-Host 'ALPHA_BRIDGE_GENUINE_33_ROLLBACK_PASS'}
        return
    }
    Run-Silent $downloaded[0].installer 'alpha.4 initial'
    Verify-Installed $downloaded[0].sha 'alpha.4 initial'
    Write-Host 'GENUINE_RELEASE_BASELINE_PASS'
    Run-Silent $downloaded[1].installer 'alpha.5 upgrade'
    Verify-Installed $downloaded[1].sha 'alpha.5 upgrade'
    Write-Host 'GENUINE_RELEASE_UPGRADE_PASS'
    Run-Silent $downloaded[0].installer 'alpha.4 rollback'
    Verify-Installed $downloaded[0].sha 'alpha.4 rollback'
    Write-Host 'GENUINE_RELEASE_ROLLBACK_PASS'
} finally {
    $uninstall=Join-Path $install 'unins000.exe'
    if(Test-Path -LiteralPath $uninstall) {
        try {
            $p=Start-Process -FilePath $uninstall -ArgumentList @('/VERYSILENT','/SUPPRESSMSGBOXES','/NORESTART') -PassThru -Wait
            if($p){$p.Dispose()}
        } catch {Write-Warning 'FAT fixture uninstall failed; GitHub runner remains disposable'}
    }
    # This is a unique RUNNER_TEMP directory created by this script,
    # never the real installation or any ArSonMix user profile.
    if($bridge -and (Test-Path -LiteralPath $sentinel)){Remove-Item -LiteralPath $sentinel -Force}
    if(Test-Path -LiteralPath $root){Remove-Item -LiteralPath $root -Recurse -Force -ErrorAction SilentlyContinue}
}
