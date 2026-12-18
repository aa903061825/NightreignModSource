import shutil

def resolve_pwsh():
    path = shutil.which('pwsh')
    if not path:
        raise FileNotFoundError('PowerShell 7 (pwsh) is required')
    return path
