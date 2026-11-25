-- Restore the backup as a separate test database (writes go only to RankingDB_RE).
IF DB_ID('RankingDB_RE') IS NOT NULL DROP DATABASE [RankingDB_RE];
GO
RESTORE DATABASE [RankingDB_RE] FROM DISK = N'C:\serverside_re\ranking\analysis\db\RankingDB_full.bak'
WITH MOVE N'RankingDB' TO N'C:\serverside_re\ranking\analysis\db\RankingDB_RE.mdf',
     MOVE N'RankingDB_log' TO N'C:\serverside_re\ranking\analysis\db\RankingDB_RE_log.ldf',
     STATS = 5;
GO
ALTER DATABASE [RankingDB_RE] SET RECOVERY SIMPLE;
GO
USE [RankingDB_RE];
GO
SET NOCOUNT ON;
SELECT COUNT(*) AS procs FROM sys.objects WHERE type = 'P';
SELECT COUNT(*) AS tables FROM sys.tables;
SELECT TOP 5 RankingSeasonNumber, RankingSeasonName, SeasonContentsType, SeasonState FROM dbo.RankingSeason ORDER BY RankingSeasonNumber;
SELECT TOP 5 TaskBaseTime, IsCompletion, LastLogID FROM dbo.SeasonInterimResultTask;
GO
