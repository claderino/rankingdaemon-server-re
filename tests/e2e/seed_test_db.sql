-- Deterministic seed data for RankingDB_RE (the writable test copy only). Single batch.
SET QUOTED_IDENTIFIER ON; SET ANSI_NULLS ON; SET ANSI_PADDING ON; SET ANSI_WARNINGS ON;
SET CONCAT_NULL_YIELDS_NULL ON; SET NUMERIC_ROUNDABORT OFF; SET ARITHABORT ON;
USE [RankingDB_RE];
SET NOCOUNT ON;
DELETE FROM dbo.PlayerSeasonResult;
DELETE FROM dbo.PlayerSeasonScore;
DELETE FROM dbo.PlayerSeasonScoreLog;
DELETE FROM dbo.SeasonPlayer;
DELETE FROM dbo.SeasonInterimScore;
DELETE FROM dbo.SeasonInterimResultTask;
DELETE FROM dbo.RankingSeasonResultSchedule;
DELETE FROM dbo.RankingSeason;
DELETE FROM dbo.BlackList;

SET IDENTITY_INSERT dbo.RankingSeason ON;
INSERT INTO dbo.RankingSeason
    (RankingSeasonNumber, RankingSeasonName, SeasonContentsType, SeasonContentsScheduleNumber, PlayerType,
     RankingMinimumPrimaryScore, StartTime, EndTime, ResultExpirationTime, SeasonState,
     SeasonStateModificationTime, RegistrationTime)
VALUES
    (10, N'RE-TEST', 1, 1, 1, 0,
     DATEADD(DAY, -1, GETDATE()), DATEADD(DAY, 30, GETDATE()), DATEADD(DAY, 60, GETDATE()),
     2, GETDATE(), GETDATE());
SET IDENTITY_INSERT dbo.RankingSeason OFF;
DECLARE @season INT = (SELECT TOP 1 RankingSeasonNumber FROM dbo.RankingSeason WHERE RankingSeasonName = N'RE-TEST');

INSERT INTO dbo.RankingSeasonResultSchedule
    (RankingSeasonNumber, RankingResultScheduleNumber, RankingResultScheduleName,
     RankingResultDetermineTime, RankingResultRewardDataGroupID, IsFinalityResult)
VALUES
    (@season, 1, N're-schedule', DATEADD(DAY, 1, GETDATE()), 1, 0);

DECLARE @i INT = 1;
WHILE @i <= 5
BEGIN
    INSERT INTO dbo.PlayerSeasonScoreLog
        (RankingSeasonNumber, RequestID, RequestTime, SeasonContentsType, SeasonContentsScheduleNumber,
         PlayerID, PlayerName, DefaultPrimaryScore, PrimaryScore, SecondaryScore, WorldID, Job,
         GuildID, GuildName, LogSummary, RegistrationTime)
    VALUES
        (@season, 1000 + @i, GETDATE(), 1, 1, 1000 + @i, N'player' + CAST(@i AS NVARCHAR(10)),
         100, @i * 1000, @i * 10, 7801, @i, NULL, NULL, N'score ' + CAST(@i AS NVARCHAR(10)), GETDATE());
    INSERT INTO dbo.SeasonPlayer (RankingSeasonNumber, PlayerID, PlayerName, WorldID, Job, GuildID, GuildName)
    VALUES (@season, 1000 + @i, N'player' + CAST(@i AS NVARCHAR(10)), 7801, @i, NULL, NULL);
    SET @i += 1;
END

-- The daemon's startup loader reads PlayerSeasonScore (not PlayerSeasonResult).
-- Mirror each deterministic score log into the live score table used by usp_LoadSeasonScorePerJob.
INSERT INTO dbo.PlayerSeasonScore
    (RankingSeasonNumber, PlayerID, AccumulatedPrimaryScore, AccumulatedSecondaryScore,
     LastModificationLogID, LastAccumulationRequestTime)
SELECT @season, PlayerID, DefaultPrimaryScore + PrimaryScore, SecondaryScore, LogID, RequestTime
FROM dbo.PlayerSeasonScoreLog
WHERE RankingSeasonNumber = @season;

-- Run the real accumulate procedure for the schedule time so PlayerSeasonResult is populated.
DECLARE @sched DATETIME = (SELECT TOP 1 RankingResultDetermineTime FROM dbo.RankingSeasonResultSchedule WHERE RankingSeasonNumber = @season);
DECLARE @rc INT;
EXEC @rc = dbo.usp_AccumulateSeasonInterimScore @TaskBaseTime = @sched;
SELECT @rc AS accumulate_rc, @season AS season;
SELECT TOP 10 PlayerID, Ranking, RankingPerJob, AccumulatedPrimaryScore, AccumulatedSecondaryScore, LogSummary
FROM dbo.PlayerSeasonResult ORDER BY PlayerID;
SELECT COUNT(*) AS seasons FROM dbo.RankingSeason;
SELECT COUNT(*) AS schedules FROM dbo.RankingSeasonResultSchedule;
SELECT COUNT(*) AS log_rows FROM dbo.PlayerSeasonScoreLog;
GO
