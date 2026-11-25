-- ===========================================================
-- Title		:	usp_AccumulateSeasonInterimScore
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.usp_AccumulateSeasonInterimScore
(
	@TaskBaseTime	DATETIME
)
AS
BEGIN
	SET NOCOUNT, XACT_ABORT ON;

	DECLARE	@INIT_TRANCOUNT		INT	= @@TRANCOUNT,
			-- Error Code
			@ERR_SUCCESS		INT = 0,
			@ERR_FAILURE		INT = 1;

	BEGIN TRY
		-- Transaction validity check
		IF	(@@NESTLEVEL = 1 AND @INIT_TRANCOUNT > 0)
			RAISERROR(N'invalid initial transaction, init trancount:%d', 16, @ERR_FAILURE, @INIT_TRANCOUNT);

		DECLARE @previousTaskBaseTime	DATETIME	= '1970-01-01',
				@IsCompletion			BIT			= 0,
				@previousLastLogID		BIGINT		= 0,
				@currentLastLogID		BIGINT		= 0,
				@thisDate				DATETIME	= GETDATE();
		
		SELECT @previousTaskBaseTime = TaskBaseTime, @IsCompletion = IsCompletion, @previousLastLogID = LastLogId
		FROM	dbo.SeasonInterimResultTask
		
		IF	(@@ROWCOUNT = 1 AND @IsCompletion = 0)
			RAISERROR(N'previous task is not complete, init trancount:%d', 16, @ERR_FAILURE, @INIT_TRANCOUNT);
			
		IF	(@previousTaskBaseTime >= @TaskBaseTime)
			RAISERROR(N'task base time is worng, init trancount:%d', 16, @ERR_FAILURE, @INIT_TRANCOUNT);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN

		BEGIN
			MERGE	dbo.SeasonInterimResultTask AS TARGET
			USING	(	VALUES
							(@previousTaskBaseTime, @TaskBaseTime, @previousLastLogID)
					)	AS SOURCE
							(PreviousTaskBaseTime, TaskBaseTime, LastLogID)
					ON TARGET.TaskBaseTime = Source.PreviousTaskBaseTime
			WHEN NOT MATCHED THEN
					INSERT(TaskBaseTime, IsCompletion, LastLogID)
					VALUES(SOURCE.TaskBaseTime, 0, 0)
			WHEN MATCHED THEN
					UPDATE
					SET		TaskBaseTime	= Source.TaskBaseTime,
							IsCompletion	= 0;
					SELECT @currentLastLogID = MAX(LogId) FROM dbo.PlayerSeasonScoreLog

			MERGE	dbo.SeasonInterimScore AS TARGET
			USING	(
						SELECT	PlayerID, RankingSeasonNumber,
								SUM(PrimaryScore)			AS AccumulatedPrimaryScore,
								SUM(SecondaryScore)			AS AccumulatedSecondaryScore,
								MAX(DefaultPrimaryScore)	AS DefaultPrimaryScore,
								MAX(Job)					AS Job,
								MAX(RequestTime)			AS LastAccumulationRequestTime,
								MAX(LogID)					AS LastModificationLogID
						FROM	dbo.PlayerSeasonScoreLog WITH(READUNCOMMITTED, INDEX(IX_PlayerSeasonScoreLog_RegistrationTime))
						--WHERE	RegistrationTime > @previousTaskBaseTime	AND	RegistrationTime <= @TaskBaseTime
						WHERE	LogID > @previousLastLogID	AND	LogID <= @currentLastLogID
						GROUP	BY PlayerID, RankingSeasonNumber
					) AS SOURCE
					(PlayerID, RankingSeasonNumber,
					 AccumulatedPrimaryScore, AccumulatedSecondaryScore, DefaultPrimaryScore,
					 Job, LastAccumulationRequestTime, LastModificationLogID)
					 ON TARGET.PlayerID = SOURCE.PlayerID AND TARGET.RankingSeasonNumber = SOURCE.RankingSeasonNumber
			WHEN MATCHED THEN
					UPDATE
					SET		AccumulatedPrimaryScore			+= SOURCE.AccumulatedPrimaryScore,
							AccumulatedSecondaryScore		+= SOURCE.AccumulatedSecondaryScore,
							LastAccumulationRequestTime		= CASE WHEN Target.LastAccumulationRequestTime < SOURCE.LastAccumulationRequestTime THEN SOURCE.LastAccumulationRequestTime ELSE Target.LastAccumulationRequestTime END,
							LastModificationLogID			= SOURCE.LastModificationLogID
			WHEN NOT MATCHED THEN
					INSERT	(RankingSeasonNumber, PlayerID, AccumulatedPrimaryScore, AccumulatedSecondaryScore, Job, LastModificationLogID, LastAccumulationRequestTime)
					VALUES	(SOURCE.RankingSeasonNumber, SOURCE.PlayerID, SOURCE.DefaultPrimaryScore + SOURCE.AccumulatedPrimaryScore, SOURCE.AccumulatedSecondaryScore, SOURCE.Job, SOURCE.LastModificationLogID, SOURCE.LastAccumulationRequestTime)
			OPTION	(MAXDOP 1);

			INSERT	dbo.PlayerSeasonResult
					(RankingSeasonNumber, RankingResultScheduleNumber, PlayerID, Ranking, RankingPerJob, AccumulatedPrimaryScore, AccumulatedSecondaryScore, LastAccumulationRequestTime, LogSummary)
			SELECT	SIS.RankingSeasonNumber, RSRS.RankingResultScheduleNumber, SIS.PlayerID, 
					RANK() OVER(PARTITION BY SIS.RankingSeasonNumber
								ORDER BY  SIS.AccumulatedPrimaryScore DESC, SIS.AccumulatedSecondaryScore DESC, SIS.LastAccumulationRequestTime DESC, LastModificationLogID DESC) AS Ranking,
					RANK() OVER(PARTITION BY SIS.RankingSeasonNumber,  SIS.Job
								ORDER BY  SIS.AccumulatedPrimaryScore DESC, SIS.AccumulatedSecondaryScore DESC, SIS.LastAccumulationRequestTime DESC, LastModificationLogID DESC) AS RankingPerJob,
					SIS.AccumulatedPrimaryScore, SIS.AccumulatedSecondaryScore, SIS.LastAccumulationRequestTime, PSSL.LogSummary
			FROM	dbo.RankingSeasonResultSchedule RSRS WITH(READUNCOMMITTED)
			INNER JOIN dbo.RankingSeason		RS		 WITH(READUNCOMMITTED, INDEX(PK_RankingSeason))			ON RSRS.RankingSeasonNumber = RS.RankingSeasonNumber
			INNER JOIN dbo.SeasonInterimScore	SIS		 WITH(READUNCOMMITTED, INDEX(PK_SeasonInterimScore))		ON RSRS.RankingSeasonNumber = SIS.RankingSeasonNumber
			LEFT OUTER JOIN dbo.BlackList		BL		 WITH(READUNCOMMITTED, INDEX(PK_BlackList))				ON SIS.PlayerID = BL.PlayerID AND RS.PlayerType = BL.PlayerType
			INNER JOIN dbo.PlayerSeasonScoreLog	PSSL	 WITH(READUNCOMMITTED, INDEX(PK_PlayerSeasonScoreLog))	ON SIS.LastModificationLogID = PSSL.LogID
			WHERE	RSRS.RankingResultDetermineTime = @TaskBaseTime AND BL.PlayerID IS NULL
			ORDER BY PlayerID, SIS.RankingSeasonNumber, RSRS.RankingResultScheduleNumber
			OPTION	(MAXDOP 1);
			
			UPDATE	dbo.SeasonInterimResultTask
			SET		IsCompletion	= 1,
					LastLogID		= @currentLastLogID
			WHERE	TaskBaseTime	= @TaskBaseTime;
		END

		IF	(@INIT_TRANCOUNT = 0)
			COMMIT;

		RETURN @ERR_SUCCESS;
	END TRY
	BEGIN CATCH

		IF	(XACT_STATE() != 0 AND @INIT_TRANCOUNT = 0)	BEGIN
			ROLLBACK;
			EXEC dbo.usp_LogError;
		END

		DECLARE	@ERR_NUMBER		INT				= ERROR_NUMBER(),
				@ERR_SEVERITY	INT				= ERROR_SEVERITY(),
				@ERR_STATE		INT				= ERROR_STATE(),
				@ERR_PROCEDURE	NVARCHAR(126)	= ERROR_PROCEDURE(),
				@ERR_MESSAGE	NVARCHAR(2048)	= ERROR_MESSAGE(),
				@ERR_CODE		INT				= @ERR_FAILURE;

		IF	(@ERR_NUMBER >= 50000)	BEGIN
			IF	(@ERR_PROCEDURE = OBJECT_NAME(@@PROCID))
				SET	@ERR_CODE = @ERR_STATE;
		END

		IF	(@@NESTLEVEL = 1)
			RAISERROR(N'[%s], %s', @ERR_SEVERITY, @ERR_CODE, @ERR_PROCEDURE, @ERR_MESSAGE);
		ELSE
			RAISERROR(@ERR_MESSAGE, @ERR_SEVERITY, @ERR_CODE);

		RETURN @ERR_CODE;
	END CATCH
END
