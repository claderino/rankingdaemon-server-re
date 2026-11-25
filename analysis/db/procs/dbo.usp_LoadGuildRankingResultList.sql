-- ===========================================================
-- Title		:	usp_LoadGuildRankingResultList
-- Author		:	추윤식 / Yoon-shik Choo (soulmate@ncsoft.com)
-- Create date	:	2016.07.01
-- Description	:	
-- ===========================================================
CREATE PROCEDURE [dbo].[usp_LoadGuildRankingResultList]
(
	@WorldClusterID SMALLINT,
	@SearchCount	INT,
	@SearchKey		BIGINT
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
		IF	(	ISNULL(@SearchCount, -1) <= 0
				OR	@SearchKey IS NULL	)
			RAISERROR(N'invalid parameter, searchCount:%d, searchKey:0x%I64X', 16, @ERR_FAILURE, @SearchCount, @SearchKey);
		
		BEGIN
			DECLARE	@currentDate	DATETIME = GETDATE()
			
			SELECT	TOP (@SearchCount)
					PSR.PlayerID, PSR.RankingSeasonNumber, PSR.RankingResultScheduleNumber, RankingResultRewardDataGroupID, SeasonContentsType, SeasonContentsScheduleNumber,
					PSR.Ranking, PSR.LastAccumulationRequestTime,
					PSR.AccumulatedPrimaryScore, PSR.AccumulatedSecondaryScore
			FROM	( 
				SELECT	RSRS.RankingSeasonNumber,
						RSRS.RankingResultScheduleNumber,
						MAX(RSRS.RankingResultScheduleNumber) OVER(PARTITION BY RSRS.RankingSeasonNumber) AS MaxRankingResultScheduleNumber,
						RSRS.RankingResultRewardDataGroupID,
						RS.SeasonContentsType, RS.SeasonContentsScheduleNumber
				FROM	dbo.RankingSeason						RS		WITH(READUNCOMMITTED)
					INNER JOIN dbo.RankingSeasonResultSchedule	RSRS	WITH(READUNCOMMITTED)
						ON RS.RankingSeasonNumber = RSRS.RankingSeasonNumber 
				WHERE	RS.ResultExpirationTime > @currentDate 
					AND RS.SeasonState = 2 
					AND RS.PlayerType = 2
					AND RSRS.RankingResultDetermineTime <= @currentDate
			) PRSRS
				INNER JOIN dbo.PlayerSeasonResult PSR WITH(READUNCOMMITTED)
					ON	PRSRS.RankingSeasonNumber		  = PSR.RankingSeasonNumber
						AND PRSRS.RankingResultScheduleNumber = PSR.RankingResultScheduleNumber
				INNER JOIN dbo.SeasonPlayer SP WITH(READUNCOMMITTED)
					ON SP.RankingSeasonNumber = PSR.RankingSeasonNumber
						AND SP.PlayerID = PSR.PlayerID
			WHERE PRSRS.RankingResultScheduleNumber = MaxRankingResultScheduleNumber
				AND SP.WorldID = @WorldClusterID
				AND PSR.PlayerID >= @SearchKey
			ORDER BY PSR.PlayerID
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

