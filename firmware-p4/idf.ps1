$ErrorActionPreference = 'Stop'

$idfDirectory = if ($env:IDF_PATH) { $env:IDF_PATH } else {
    Join-Path $env:USERPROFILE 'esp\v5.4.1\esp-idf'
}
$pythonDirectory = if ($env:IDF_PYTHON_ENV_PATH) { $env:IDF_PYTHON_ENV_PATH } else {
    $toolsDirectory = if ($env:IDF_TOOLS_PATH) { $env:IDF_TOOLS_PATH } else {
        Join-Path $env:USERPROFILE '.espressif'
    }
    Join-Path $toolsDirectory 'python_env\idf5.4_py3.11_env'
}
$python = Join-Path $pythonDirectory 'Scripts\python.exe'
$export = Join-Path $idfDirectory 'export.ps1'
if (!(Test-Path -LiteralPath $python) -or !(Test-Path -LiteralPath $export)) {
    throw 'ESP-IDF 5.4.1 est introuvable. Vérifie IDF_PATH et IDF_PYTHON_ENV_PATH.'
}

$env:IDF_PYTHON_ENV_PATH = $pythonDirectory
$env:Path = "$(Split-Path -Parent $python);$env:Path"
. $export
& $python (Join-Path $idfDirectory 'tools\idf.py') -C $PSScriptRoot @args
exit $LASTEXITCODE
