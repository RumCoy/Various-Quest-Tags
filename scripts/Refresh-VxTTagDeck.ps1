param(
    [Parameter(Mandatory = $true)][string]$RepositoryUrl,
    [Parameter(Mandatory = $true)][string]$Ref,
    [Parameter(Mandatory = $true)][string]$WorkDir,
    [Parameter(Mandatory = $true)][string]$ShaHeaderPath,
    [Parameter(Mandatory = $true)][string]$ShaPath,
    [string]$SourceDir = ''
)

Set-StrictMode -Version Latest
$ErrorActionPreference = 'Stop'

function Write-IfChanged {
    param(
        [Parameter(Mandatory = $true)][string]$Path,
        [Parameter(Mandatory = $true)][AllowEmptyString()][string]$Content
    )

    $parent = Split-Path -Parent $Path
    if ($parent) {
        New-Item -ItemType Directory -Force -Path $parent | Out-Null
    }

    if (Test-Path -LiteralPath $Path -PathType Leaf) {
        $existing = [System.IO.File]::ReadAllText((Resolve-Path -LiteralPath $Path).Path)
        if ($existing -ceq $Content) {
            return
        }
    }

    $utf8WithoutBom = [System.Text.UTF8Encoding]::new($false)
    [System.IO.File]::WriteAllText($Path, $Content, $utf8WithoutBom)
}

function Invoke-Git {
    param(
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [string]$WorkingDirectory = ''
    )

    $previous = $ErrorActionPreference
    $ErrorActionPreference = 'Continue'
    try {
        if ($WorkingDirectory) {
            $output = & git -C $WorkingDirectory @Arguments 2>&1
        } else {
            $output = & git @Arguments 2>&1
        }
        if ($LASTEXITCODE -ne 0) {
            throw "git $($Arguments -join ' ') failed:`n$($output -join [Environment]::NewLine)"
        }
        return @($output)
    } finally {
        $ErrorActionPreference = $previous
    }
}

function Get-GitFirstLine {
    param(
        [Parameter(Mandatory = $true)][string[]]$Arguments,
        [string]$WorkingDirectory = ''
    )

    $lines = @(Invoke-Git -Arguments $Arguments -WorkingDirectory $WorkingDirectory)
    if ($lines.Count -eq 0) {
        throw "git $($Arguments -join ' ') returned no output"
    }
    return $lines[0].ToString().Trim()
}

$resolvedSource = $null
$resolvedSha = $null

if ($SourceDir) {
    if (-not (Test-Path -LiteralPath $SourceDir -PathType Container)) {
        throw "Tag Deck source not found: $SourceDir"
    }

    $resolvedSource = (Resolve-Path -LiteralPath $SourceDir).Path

    if (Test-Path -LiteralPath (Join-Path $resolvedSource '.git')) {
        $resolvedSha = Get-GitFirstLine -WorkingDirectory $resolvedSource -Arguments @('rev-parse', 'HEAD')
    } else {
        $resolvedSha = 'local-unversioned'
    }
} else {
    New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
    $repoDir = Join-Path $WorkDir 'repo'

    if (-not (Test-Path -LiteralPath (Join-Path $repoDir '.git') -PathType Container)) {
        if (Test-Path -LiteralPath $repoDir) {
            Remove-Item -LiteralPath $repoDir -Recurse -Force
        }
        Invoke-Git -Arguments @('clone', '--filter=blob:none', '--no-checkout', $RepositoryUrl, $repoDir) | Out-Null
    } else {
        Invoke-Git -WorkingDirectory $repoDir -Arguments @('remote', 'set-url', 'origin', $RepositoryUrl) | Out-Null
    }

    Invoke-Git -WorkingDirectory $repoDir -Arguments @('fetch', '--force', '--prune', 'origin', $Ref) | Out-Null
    Invoke-Git -WorkingDirectory $repoDir -Arguments @('checkout', '--detach', '--force', 'FETCH_HEAD') | Out-Null

    $resolvedSource = $repoDir
    $resolvedSha = Get-GitFirstLine -WorkingDirectory $repoDir -Arguments @('rev-parse', 'HEAD')
}

$resourceGenerator = Join-Path $resolvedSource 'tools\build_vxt_resource.py'
if (-not (Test-Path -LiteralPath $resourceGenerator -PathType Leaf)) {
    throw "Missing VxT resource generator: $resourceGenerator"
}
$resourcePython = Get-Command python.exe -ErrorAction SilentlyContinue
$resourcePythonPrefix = @()
if (-not $resourcePython) {
    $resourcePython = Get-Command py.exe -ErrorAction SilentlyContinue
    if (-not $resourcePython) { throw 'Python 3 required for VxT resource generation.' }
    $resourcePythonPrefix = @('-3')
}
$resourceArguments = @($resourcePythonPrefix) + @(
    $resourceGenerator, '--source-dir', $resolvedSource,
    '--embedded-output-dir', $WorkDir,
    '--version-header-output', $ShaHeaderPath, '--source-sha', $resolvedSha)
$oldPreference = $ErrorActionPreference
$ErrorActionPreference = 'Continue'
try {
    & $resourcePython.Source @resourceArguments
    $resourceExitCode = $LASTEXITCODE
} finally {
    $ErrorActionPreference = $oldPreference
}
if ($resourceExitCode -ne 0) { throw 'VxT resource build failed.' }

Write-IfChanged -Path $ShaPath -Content ($resolvedSha + [Environment]::NewLine)


Write-Output "Tag Deck: ref=$Ref sha=$resolvedSha source=$resolvedSource"
