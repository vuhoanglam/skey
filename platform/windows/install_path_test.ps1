# Exercise the packaged location checker without running setup, registering
# anything, or changing the ACL of an existing directory.
param([Parameter(Mandatory=$true)][string]$Guard)
$ErrorActionPreference = 'Stop'
function Check([string]$action, [string]$path, [int]$expected) {
    $process = Start-Process -FilePath $Guard -ArgumentList "$action ""$path""" -Wait -PassThru
    if ($process.ExitCode -ne $expected) {
        throw "$action $path returned $($process.ExitCode), expected $expected"
    }
}
Check '?' '\\server\share\SKey' 1
Check '?' "$env:SystemDrive\..\SKey" 1
Check '?' "$env:SystemDrive\AnotherApp" 1

$identity = [Security.Principal.WindowsIdentity]::GetCurrent()
$principal = New-Object Security.Principal.WindowsPrincipal($identity)
# Everyone may add folders in ProgramData, so an empty one there can become a junction.
Check '?' "$env:ProgramData\SKey" 2
if (!$principal.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)) {
    # An ordinary user's own directory cannot become a machine-wide DLL path.
    $dir = Join-Path ([IO.Path]::GetTempPath()) ([guid]::NewGuid())
    [void][IO.Directory]::CreateDirectory($dir)
    try { Check '+' "$dir\SKey" 2 } finally { [IO.Directory]::Delete($dir) }
    return
}

# On an elevated Windows runner verify the resulting security descriptor,
# independently of the SDDL passed to CreateDirectory by the checker.
$dir = "$env:SystemDrive\SKey test $([guid]::NewGuid())"
$acl = New-Object Security.AccessControl.DirectorySecurity
$acl.SetSecurityDescriptorSddlForm('O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)')
[void][IO.Directory]::CreateDirectory($dir,$acl)
$leaf = "$dir\SKey"
try {
    Check '?' $leaf 0
    if (Test-Path -LiteralPath $leaf) { throw 'Preview created a directory' }
    Check '+' $leaf 0
    $security = Get-Acl -LiteralPath $leaf
    $sid = [Security.Principal.SecurityIdentifier]
    if (!$security.AreAccessRulesProtected -or $security.GetOwner($sid).Value -ne 'S-1-5-32-544') {
        throw 'Expected a protected directory owned by Administrators'
    }
    $rights = @{'S-1-5-18'=0x1f01ff; 'S-1-5-32-544'=0x1f01ff; 'S-1-5-32-545'=0x1200a9;
                'S-1-15-2-1'=0x1200a9; 'S-1-15-2-2'=0x1200a9}
    foreach ($rule in $security.GetAccessRules($true,$true,$sid)) {
        $id = $rule.IdentityReference.Value
        if ($rule.AccessControlType -ne 'Allow' -or $rule.InheritanceFlags -ne 3 -or
            $rights[$id] -ne [int]$rule.FileSystemRights) { throw "Unexpected grant for $id" }
        $rights.Remove($id)
    }
    if ($rights.Count) { throw 'Missing grants' }
    [IO.File]::WriteAllText("$leaf\keep",'keep')
    Check '+' $leaf 3
    if ([IO.File]::ReadAllText("$leaf\keep") -ne 'keep') { throw 'Unexpected overwrite' }
    Check '=' $leaf 0
    foreach ($mask in 'SD','WD','WO','0x40','0x2','0x4','0x100') {
        $acl.SetSecurityDescriptorSddlForm("O:BAD:P(A;OICI;FA;;;SY)(A;OICI;FA;;;BA)(A;;$mask;;;AU)")
        [IO.Directory]::SetAccessControl($dir,$acl)
        Check '=' $leaf 2
    }
} finally {
    [IO.File]::Delete("$leaf\keep")
    if (Test-Path -LiteralPath $leaf) { [IO.Directory]::Delete($leaf) }
    [IO.Directory]::Delete($dir)
}
