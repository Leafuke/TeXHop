# Publish the verified artifact, without cloning winget-pkgs or changing the fork's master.
[CmdletBinding(SupportsShouldProcess)]
param(
    [Parameter(Mandatory)][ValidatePattern('^v[0-9]+\.[0-9]+\.[0-9]+$')][string]$Tag,
    [Parameter(Mandatory)][version]$Previous,
    [Parameter(Mandatory)][long]$RunId,
    [Parameter(Mandatory)][string]$Manifest
)
$ErrorActionPreference = 'Stop'
$PSNativeCommandUseErrorActionPreference = $true
$version = $Tag.Substring(1)
$upstream = 'repos/microsoft/winget-pkgs'
$fork = 'repos/Leafuke/winget-pkgs'
$root = 'manifests/l/Leafuke/TeXHop'
$branch = "texhop-$version"
$run = "https://github.com/Leafuke/TeXHop/actions/runs/$RunId"

function Send-GitHubRequest([string]$Endpoint, [hashtable]$Data) {
    Write-Host "POST $Endpoint"
    $Data | ConvertTo-Json -Depth 6 -Compress | gh api $Endpoint --method POST --input - | ConvertFrom-Json
}

function Get-SubmissionParent($UpstreamCommit, $ForkCommit) {
    if ($UpstreamCommit.sha -eq $ForkCommit.sha) { return $UpstreamCommit }
    # A public_repo token cannot introduce upstream workflow changes into the fork.
    # In that case branch from the fork's unmodified ancestor. GitHub compares
    # the PR from the merge base, so newer manifests on master stay untouched.
    $select = '.[] | select(.name=="workflows") | .sha'
    $current = gh api "$upstream/contents/.github?ref=$($UpstreamCommit.sha)" --jq $select
    $known = gh api "$fork/contents/.github?ref=$($ForkCommit.sha)" --jq $select
    if ($current -and $current -eq $known) { return $UpstreamCommit }
    $comparison = gh api "$fork/compare/$($ForkCommit.sha)...$($UpstreamCommit.sha)?per_page=1" | ConvertFrom-Json
    if ($comparison.status -ne 'ahead') { throw 'Fork has diverged. Review its master before submitting.' }
    Write-Host "Keeping the fork's workflow files unchanged, branching from $($ForkCommit.sha)"
    return $ForkCommit
}

$master = gh api "$upstream/branches/master" | ConvertFrom-Json
$base = $master.commit.sha
$versions = gh api "$upstream/contents/${root}?ref=$base" --jq '.[].name'
$latest = $versions | ForEach-Object { [version]$_ } | Sort-Object -Descending | Select-Object -First 1
if ($latest -ge [version]$version) { Write-Host "Already published through $latest"; return }
if (!$latest -or $latest -ne $Previous) { throw "Upstream changed to $latest. Repeat the upgrade test." }
$existing = gh api "$upstream/pulls?state=open&head=Leafuke:$branch" --jq '.[].html_url'
if ($existing) { Write-Host "Already open at $existing"; return }
$search = gh api 'search/issues' -X GET -f "q=repo:microsoft/winget-pkgs is:pr is:open TeXHop in:title" | ConvertFrom-Json
if ($search.incomplete_results -or $search.total_count) {
    throw "Check for overlapping TeXHop submissions before retrying. $($search.items.html_url)"
}

$files = @(Get-ChildItem -LiteralPath $Manifest -File -Recurse)
if ($files.Count -ne 4) { throw 'Expected exactly four manifest files' }
$hashes = @{}
$entries = foreach ($suffix in '', '.installer', '.locale.en-US', '.locale.zh-CN') {
    $name = "Leafuke.TeXHop$suffix.yaml"
    $file = $files | Where-Object Name -CEQ $name
    if (!$file -or $file.LinkType) { throw "Missing or linked manifest $name" }
    $content = [IO.File]::ReadAllText($file.FullName)
    $lines = $content -split '\r?\n'
    if ('PackageIdentifier: Leafuke.TeXHop' -cnotin $lines -or "PackageVersion: $version" -cnotin $lines) {
        throw "Mismatched package in $name"
    }
    $path = "$root/$version/$name"
    $hashes[$path] = git hash-object --no-filters -- $file.FullName
    @{ path = $path; mode = '100644'; type = 'blob'; content = $content }
}
$release = gh api "repos/Leafuke/TeXHop/releases/tags/$Tag" | ConvertFrom-Json
$url = "https://github.com/Leafuke/TeXHop/releases/download/$Tag/TeXHop-$Tag-windows-x64.zip"
$asset = $release.assets | Where-Object browser_download_url -CEQ $url
$installer = ($entries | Where-Object path -like '*.installer.yaml').content -split '\r?\n'
if ($release.draft -or $release.prerelease -or $asset.digest -notmatch '^sha256:([a-f0-9]{64})$' -or
    "  InstallerUrl: $url" -cnotin $installer -or "  InstallerSha256: $($Matches[1])" -notin $installer) {
    throw 'Published ZIP no longer matches the tested manifest'
}

$title = "Update: Leafuke.TeXHop to $version"
$body = @"
## 📖 Description

Update Leafuke.TeXHop from $Previous to [$version](https://github.com/Leafuke/TeXHop/releases/tag/$Tag).
The Windows x64 ZIP keeps the portable command alias **texhop**.

[Windows verification]($run) covered clean installation, launch and exit, all nine installed file hashes, language preference retention and uninstall. The upgrade test used WinGet with local manifests for both versions and checked the $Previous executable against a separate installation from the community source. No related issue.

## ✅ Checklist

- [x] Signed the [Contributor License Agreement](https://cla.opensource.microsoft.com)

## 📦 Manifest Checklist

- [x] Checked for overlapping pull requests
- [x] Only one package version added
- [x] Validated with winget validate --manifest
- [x] Tested with winget install --manifest
- [x] Validated the manifest schema
"@
$forkMaster = gh api "$fork/branches/master" | ConvertFrom-Json
$parent = Get-SubmissionParent $master.commit $forkMaster.commit
if (!$PSCmdlet.ShouldProcess("microsoft/winget-pkgs via Leafuke:$branch", $title)) { return }
if ((gh api user --jq '.login') -cne 'Leafuke') { throw 'Expected the owner of the TeXHop fork' }
# GitHub can return 404 on a write to a public repository when a token is read-only.
$scopes = gh api user --include --silent | Where-Object { $_ -match '^X-OAuth-Scopes:' }
if ($scopes -and $scopes -notmatch '\b(public_repo|repo)\b') {
    throw 'WINGET_TOKEN lacks public_repo. Check the scope on the classic token saved in Actions.'
}
if ((gh api $fork --jq '.permissions.push') -ne 'true') { throw 'No push access to the WinGet fork' }

# A retry may reuse a branch only when its entire diff matches the tested files.
$ref = gh api "$fork/git/matching-refs/heads/$branch" | ConvertFrom-Json |
    Where-Object ref -CEQ "refs/heads/$branch"
if (!$ref) {
    $tree = Send-GitHubRequest "$fork/git/trees" @{ base_tree = $parent.commit.tree.sha; tree = $entries }
    $identity = @{ name = 'Leafuke'; email = '91834856+Leafuke@users.noreply.github.com' }
    $commit = Send-GitHubRequest "$fork/git/commits" @{
        message = "Update Leafuke.TeXHop to $version"
        tree = $tree.sha; parents = @($parent.sha); author = $identity; committer = $identity
    }
    $ref = Send-GitHubRequest "$fork/git/refs" @{ ref = "refs/heads/$branch"; sha = $commit.sha }
}
$diff = gh api "$fork/compare/$base...$($ref.object.sha)" | ConvertFrom-Json
if ($diff.ahead_by -ne 1 -or $diff.files.Count -ne 4) { throw "Unexpected commits or files on $branch" }
foreach ($file in $diff.files) {
    if ($file.status -ne 'added' -or $file.sha -cne $hashes[$file.filename]) { throw "Unexpected diff for $($file.filename)" }
}
$pr = Send-GitHubRequest "$upstream/pulls" @{ title = $title; head = "Leafuke:$branch"; base = 'master'; body = $body }
Write-Host $pr.html_url
if ($env:GITHUB_STEP_SUMMARY) { "[$title]($($pr.html_url))" >> $env:GITHUB_STEP_SUMMARY }
