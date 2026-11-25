# Dump the object definitions and column schemas of RankingDB (read-only) into analysis\db\.
$out = "C:\serverside_re\ranking\analysis\db\procs"
New-Item -ItemType Directory -Force -Path $out | Out-Null
$cn = New-Object System.Data.SqlClient.SqlConnection("Server=localhost\SQLEXPRESS;Database=RankingDB;Integrated Security=True;TrustServerCertificate=True")
$cn.Open()

$namesCmd = $cn.CreateCommand()
$namesCmd.CommandText = "SELECT s.name + '.' + o.name FROM sys.objects o JOIN sys.schemas s ON s.schema_id = o.schema_id WHERE o.type IN ('P','V','TF','FN') ORDER BY o.name"
$r = $namesCmd.ExecuteReader()
$names = @()
while ($r.Read()) { $names += $r.GetString(0) }
$r.Close()

$defCmd = $cn.CreateCommand()
$defCmd.CommandText = "SELECT OBJECT_DEFINITION(OBJECT_ID(@n))"
$p = $defCmd.Parameters.Add("@n", [System.Data.SqlDbType]::NVarChar, 400)
foreach ($n in $names) {
    $p.Value = $n
    $def = $defCmd.ExecuteScalar()
    $file = Join-Path $out (($n -replace '[^\w.-]', '_') + '.sql')
    [IO.File]::WriteAllText($file, [string]$def, [Text.Encoding]::UTF8)
}

# Column schemas with types and lengths.
$colCmd = $cn.CreateCommand()
$colCmd.CommandText = @"
SELECT t.name AS tbl, c.column_id, c.name AS col, ty.name AS type, c.max_length, c.precision, c.scale, c.is_nullable, c.is_identity
FROM sys.columns c
JOIN sys.tables t ON t.object_id = c.object_id
JOIN sys.types ty ON ty.user_type_id = c.user_type_id
ORDER BY t.name, c.column_id
"@
$r = $colCmd.ExecuteReader()
$lines = @("tbl|column_id|col|type|max_length|precision|scale|is_nullable|is_identity")
while ($r.Read()) {
    $lines += ($r.GetString(0) + "|" + $r.GetInt32(1) + "|" + $r.GetString(2) + "|" + $r.GetString(3) + "|" + $r.GetInt16(4) + "|" + $r.GetByte(5) + "|" + $r.GetByte(6) + "|" + $r.GetBoolean(7) + "|" + $r.GetBoolean(8))
}
$r.Close()
[IO.File]::WriteAllLines("C:\serverside_re\ranking\analysis\db\columns.txt", $lines, [Text.Encoding]::UTF8)

# Primary keys / unique indexes.
$keyCmd = $cn.CreateCommand()
$keyCmd.CommandText = @"
SELECT t.name AS tbl, i.name AS idx, i.is_primary_key, i.is_unique, c.name AS col
FROM sys.indexes i
JOIN sys.tables t ON t.object_id = i.object_id
JOIN sys.index_columns ic ON ic.object_id = i.object_id AND ic.index_id = i.index_id
JOIN sys.columns c ON c.object_id = ic.object_id AND c.column_id = ic.column_id
WHERE i.is_primary_key = 1 OR i.is_unique = 1
ORDER BY t.name, i.name, ic.key_ordinal
"@
$r = $keyCmd.ExecuteReader()
$lines = @("tbl|idx|is_pk|is_unique|col")
while ($r.Read()) {
    $lines += ($r.GetString(0) + "|" + $r.GetString(1) + "|" + $r.GetBoolean(2) + "|" + $r.GetBoolean(3) + "|" + $r.GetString(4))
}
$r.Close()
[IO.File]::WriteAllLines("C:\serverside_re\ranking\analysis\db\keys.txt", $lines, [Text.Encoding]::UTF8)

$cn.Close()
"procs dumped: $($names.Count)"
Get-ChildItem $out | Select-Object Name, @{n='Lines';e={(Get-Content $_.FullName).Count}} | Format-Table -AutoSize
