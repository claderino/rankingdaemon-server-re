# Verify that the exact connection string in tests\e2e\cert-test.cfg works through ODBC
# (SQLDriverConnectW, the same call the reconstructed daemon's Db layer makes).
# The daemon reads the cert file raw (fread up to 1000 bytes, CP_ACP -> wide, whole buffer),
# so the file must contain ONLY the connection string - no comments.
$cs = (Get-Content "C:\serverside_re\ranking\tests\e2e\cert-test.cfg" -Raw).Trim()
"connection string: $cs"
$cn = New-Object System.Data.Odbc.OdbcConnection($cs)
$cn.Open()
"opened: $($cn.State), server: $($cn.DataSource), database: $($cn.Database)"
$cmd = $cn.CreateCommand()
$cmd.CommandText = "SELECT COUNT(*) FROM dbo.PlayerSeasonResult"
"PlayerSeasonResult rows: $($cmd.ExecuteScalar())"
$cmd.CommandText = "{?=CALL dbo.usp_LoadActivatedSeason}"
# ODBC call syntax needs a return-value parameter; use CommandType.StoredProcedure instead:
$cmd2 = $cn.CreateCommand()
$cmd2.CommandType = [System.Data.CommandType]::StoredProcedure
$cmd2.CommandText = "dbo.usp_LoadActivatedSeason"
$p = $cmd2.Parameters.Add("@RETURN_VALUE", [System.Data.Odbc.OdbcType]::Int)
$p.Direction = [System.Data.ParameterDirection]::ReturnValue
$r = $cmd2.ExecuteReader()
$cols = @()
for ($i = 0; $i -lt $r.FieldCount; $i++) { $cols += $r.GetName($i) }
"columns: $($cols -join ', ')"
while ($r.Read()) { "season: $($r.GetInt32(0)) $($r.GetString(1)) type=$($r.GetInt16(2)) state=$($r.GetInt16(9))" }
"return value: $($p.Value)"
$r.Close()
$cn.Close()
"ODBC OK"
