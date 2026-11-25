-- ===========================================================
-- Title		:	usp_RetrieveRankingResultList
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.10.06
-- Description	:	
-- ===========================================================
CREATE PROCEDURE dbo.usp_RetrieveRankingResultList
(
	@PlayerID		BIGINT,
	@PlayerType		SMALLINT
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

		-- Parameter validity check
		IF	(		ISNULL(@PlayerID,	-1)	< 1
				OR	ISNULL(@PlayerType,	-1) < 1
			)
			RAISERROR(N'invalid parameter, playerId:0x%I64X, @PlayerType:%d', 16, @ERR_FAILURE, @PlayerID, @PlayerType);
		
		BEGIN
			DECLARE	@currentDate	DATETIME = GETDATE()
			
			DECLARE @PlayerRankingSeasonResultSchedule	TABLE
			(
				PlayerID						BIGINT		NOT NULL, 
				RankingSeasonNumber				INT			NOT NULL,
				RankingResultScheduleNumber		SMALLINT	NOT NULL,	
				RankingResultRewardDataGroupID	SMALLINT	NOT NULL,
				SeasonContentsType				SMALLINT	NOT NULL,
				SeasonContentsScheduleNumber	INT			NOT NULL
			)
			
			INSERT	@PlayerRankingSeasonResultSchedule
					(PlayerID, RankingSeasonNumber, RankingResultScheduleNumber, RankingResultRewardDataGroupID, SeasonContentsType, SeasonContentsScheduleNumber)
			SELECT	@PlayerID, RankingSeasonNumber, RankingResultScheduleNumber, RankingResultRewardDataGroupID, SeasonContentsType, SeasonContentsScheduleNumber
			FROM	( 
				SELECT	RSRS.RankingSeasonNumber,
						RSRS.RankingResultScheduleNumber,
						MAX(RSRS.RankingResultScheduleNumber) OVER(PARTITION BY RSRS.RankingSeasonNumber) AS MaxRankingResultScheduleNumber,
						RSRS.RankingResultRewardDataGroupID,
						RS.SeasonContentsType, RS.SeasonContentsScheduleNumber
				FROM	dbo.RankingSeason						RS		WITH(READUNCOMMITTED)
					INNER JOIN dbo.RankingSeasonResultSchedule	RSRS	WITH(READUNCOMMITTED)
						ON RS.RankingSeasonNumber = RSRS.RankingSeasonNumber AND RSRS.RankingResultDetermineTime <= @currentDate
				WHERE	RS.ResultExpirationTime > @currentDate AND RS.SeasonState = 2 AND RS.PlayerType = @PlayerType
			) SDList
			WHERE RankingResultScheduleNumber = MaxRankingResultScheduleNumber;
			
			SELECT	PRSRS.PlayerID, PRSRS.RankingSeasonNumber, PRSRS.RankingResultScheduleNumber, PRSRS.RankingResultRewardDataGroupID,
					PRSRS.SeasonContentsType, PRSRS.SeasonContentsScheduleNumber, PSR.Ranking, PSR.RankingPerJob, PSR.LastAccumulationRequestTime,
					PSR.AccumulatedPrimaryScore, PSR.AccumulatedSecondaryScore
			FROM	@PlayerRankingSeasonResultSchedule PRSRS
				INNER JOIN dbo.PlayerSeasonResult PSR WITH(READUNCOMMITTED)
				ON	PRSRS.RankingSeasonNumber		  = PSR.RankingSeasonNumber
				AND PRSRS.RankingResultScheduleNumber = PSR.RankingResultScheduleNumber
				AND	PRSRS.PlayerID					  = PSR.PlayerID;
		END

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
