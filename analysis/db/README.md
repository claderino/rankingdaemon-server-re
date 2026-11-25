# RankingDB reference capture (read-only from the production instance, 2026-11-24)

The production SQL Server (`localhost\SQLEXPRESS`, Windows auth as Administrator) hosts
`RankingDB`, the database the live RankingDaemon connects to. Everything below was captured
READ-ONLY. Writable test copy: database `RankingDB_RE` (backup/restore of RankingDB, files under
`analysis\db\`), used by all tests. Test connection string: `tests\e2e\cert-test.cfg`.

## Contents

- `procs\*.sql` - `OBJECT_DEFINITION` of all 26 stored procedures/views of RankingDB (the 11 the
  daemon calls: `usp_LoadActivatedSeason`, `usp_LoadResultSeason`, `usp_LoadSeasonResultSchedule`,
  `usp_LoadLastAccumulateSeasonScoreTaskTime`, `usp_LoadSeasonScorePerJob`,
  `usp_AccumulateSeasonInterimScore`, `usp_InsertPlayerSeasonScore`, `usp_DeleteBlackList`,
  `usp_InsertBlackList`, `usp_RetrieveRankingResultList`, `usp_LoadGuildRankingResultList`).
- `columns.txt` - every column of the 11 tables (name, type, max_length, nullable, identity).
- `keys.txt` - primary keys and unique indexes.
- `dump_schema.ps1` - the capture script (rerunnable, read-only).
- `step1_backup.sql`, `step2_restore_test.sql` - backup of RankingDB and restore as RankingDB_RE.
- `RankingDB_full.bak`, `RankingDB_RE.mdf/.ldf` - the backup and the test database files.

## Facts this resolves (previously UNVERIFIED in the reports)

- Return codes of every `usp_*`: 0 = success, 1 = failure, and `usp_InsertPlayerSeasonScore`
  additionally returns 2 = "request already exists" (RAISERROR state). This is the `dbRetValue == 2`
  the jobs special-case (fail reason 0x12 / 7).
- `usp_InsertPlayerSeasonScore` parameter list (21 parameters): @RankingSeasonNumber INT,
  @RequestID BIGINT, @RequestTime DATETIME, @SeasonContentsType SMALLINT,
  @SeasonContentsScheduleNumber INT, @PlayerID BIGINT, @PlayerType SMALLINT, @PlayerName
  NVARCHAR(32), @DefaultPrimaryScore BIGINT, @PrimaryScore BIGINT, @SecondaryScore BIGINT,
  @WorldID SMALLINT, @Job SMALLINT, @GuildID BIGINT (nullable), @GuildName NVARCHAR(32) (nullable),
  @LogSummary NVARCHAR(400) (nullable), @LastModificationLogID BIGINT OUTPUT,
  @AccumulatedPrimaryScore BIGINT OUTPUT, @AccumulatedSecondaryScore BIGINT OUTPUT,
  @IsBlack BIT OUTPUT. It writes `PlayerSeasonScoreLog`, MERGE-updates `SeasonPlayer` and
  `PlayerSeasonScore`; on a duplicate RequestID+RankingSeasonNumber it returns 2.
- `usp_LoadActivatedSeason` returns the 12 columns of `dbo.RankingSeason` (RankingSeasonNumber,
  RankingSeasonName, SeasonContentsType, SeasonContentsScheduleNumber, PlayerType,
  RankingMinimumPrimaryScore, StartTime, EndTime, ResultExpirationTime, SeasonState,
  SeasonStateModificationTime, RegistrationTime) for rows with StartTime <= now < EndTime and
  SeasonState = 2. `usp_LoadResultSeason` is the same shape for finished seasons.
- `usp_LoadSeasonResultSchedule(@RankingSeasonNumber INT)` returns the 7 columns of
  `dbo.RankingSeasonResultSchedule`.
- `usp_LoadSeasonScorePerJob(@RankingSeasonNumber INT, @LimitCount INT, @Job SMALLINT)` returns 12
  columns: RankingSeasonNumber, PlayerID, PlayerName, AccumulatedPrimaryScore,
  AccumulatedSecondaryScore, WorldID, Job, GuildID, GuildName, LastModificationLogID,
  LastAccumulationRequestTime, LogSummary - TOP(@LimitCount) ordered by AccumulatedPrimaryScore
  DESC, AccumulatedSecondaryScore DESC, excluding blacklisted players.
  NOTE: the daemon passes its `seasonContentsType` where the SP expects @RankingSeasonNumber and
  config max-search-count-one-time as @LimitCount - see REPORT_jobs_db.md §5.7 (the third input is
  the literal 1 in some paths); reconcile against the binary.
- `usp_RetrieveRankingResultList(@PlayerID BIGINT, @PlayerType SMALLINT)` returns 11 columns:
  PlayerID, RankingSeasonNumber, RankingResultScheduleNumber, RankingResultRewardDataGroupID,
  SeasonContentsType, SeasonContentsScheduleNumber, Ranking, RankingPerJob,
  LastAccumulationRequestTime, AccumulatedPrimaryScore, AccumulatedSecondaryScore.
- `usp_LoadGuildRankingResultList(@WorldClusterID SMALLINT, @SearchCount INT, @SearchKey BIGINT)`
  returns 10 columns: PlayerID, RankingSeasonNumber, RankingResultScheduleNumber,
  RankingResultRewardDataGroupID, SeasonContentsType, SeasonContentsScheduleNumber, Ranking,
  LastAccumulationRequestTime, AccumulatedPrimaryScore, AccumulatedSecondaryScore, ordered by
  PlayerID, PlayerID >= @SearchKey, TOP(@SearchCount), PlayerType = 2 seasons only.
- `usp_AccumulateSeasonInterimScore(@TaskBaseTime DATETIME)`: merges SeasonInterimResultTask,
  accumulates SeasonInterimScore from PlayerSeasonScoreLog in the LogID window, writes
  PlayerSeasonResult with RANK() / RANK() per job, marks the task complete. No result columns.
- `usp_LoadLastAccumulateSeasonScoreTaskTime` returns 2 columns: TaskBaseTime, IsCompletion.
- `usp_DeleteBlackList(@PlayerID BIGINT, @PlayerType SMALLINT)` /
  `usp_InsertBlackList(@PlayerID BIGINT, @PlayerType SMALLINT)` - no result columns; see the .sql
  files for the exact return codes (delete returns 2 when the row did not exist).

## Table schemas (summary; full list in columns.txt)

RankingSeason (PK RankingSeasonNumber identity; UX SeasonContentsType+SeasonContentsScheduleNumber),
RankingSeasonResultSchedule (PK season+schedule; UX season), PlayerSeasonScoreLog (PK LogID
identity; UK RequestID+RankingSeasonNumber), PlayerSeasonScore (PK season+player),
PlayerSeasonResult (PK season+schedule+player), SeasonPlayer (PK season+player),
SeasonInterimScore (PK season+player), SeasonInterimResultTask (TaskBaseTime...), BlackList
(PK PlayerID+PlayerType, RegistrationTime, ExpirationTime), BlackListArchive, ErrorLog.

Live data present in the copy: seasons 1 (Toi, type 6), 3 (WWV, type 4), 4 (3v3, type 3),
5 (1v1, type 1), 6 (Tower, type 5), all SeasonState = 2; one SeasonInterimResultTask row
(2026-11-24 14:40:00, IsCompletion = 1).
