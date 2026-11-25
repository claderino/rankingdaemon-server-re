-- Create a writable test copy of the production RankingDB (the source is only read).
BACKUP DATABASE [RankingDB] TO DISK = N'C:\serverside_re\ranking\analysis\db\RankingDB_full.bak' WITH INIT, STATS = 5;
GO
RESTORE FILELISTONLY FROM DISK = N'C:\serverside_re\ranking\analysis\db\RankingDB_full.bak';
GO
