-- ===========================================================
-- Title		:	usp_LoadSeasonScorePerJob
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.usp_LoadSeasonScorePerJob
(
	  @RankingSeasonNumber	INT,
	  @LimitCount			INT,
	  @Job					SMALLINT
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
		IF	(		ISNULL(@RankingSeasonNumber,	-1) < 1
				OR	ISNULL(@LimitCount,				-1) < 1
				OR	ISNULL(@Job,					-1) < 1
			)
			RAISERROR(N'invalid parameter, rankingSeasonNumber:%d, limitCount:%d, job:%d',
								16, @ERR_FAILURE, @RankingSeasonNumber, @LimitCount, @Job);

		BEGIN
			DECLARE @playerType					SMALLINT	= 0,
					@rankingMinimumPrimaryScore	BIGINT		= 0;
			
			SELECT	@playerType					= PlayerType,
					@rankingMinimumPrimaryScore	= RankingMinimumPrimaryScore
			FROM	dbo.RankingSeason
			WHERE	RankingSeasonNumber = @RankingSeasonNumber
			IF	(@playerType < 1)
				RAISERROR(N'invalid ranking season, rankingSeasonNumber:%d', 16, @ERR_FAILURE, @RankingSeasonNumber);
				
			SELECT	TOP(@LimitCount) PSS.RankingSeasonNumber, PSS.PlayerID, SP.PlayerName,
					PSS.AccumulatedPrimaryScore, PSS.AccumulatedSecondaryScore,
					SP.WorldID, SP.Job, SP.GuildID, SP.GuildName, PSS.LastModificationLogID, PSS.LastAccumulationRequestTime, PSSL.LogSummary
			FROM	dbo.SeasonPlayer			AS SP
			INNER JOIN dbo.PlayerSeasonScore	AS PSS
					ON	SP.RankingSeasonNumber		=  PSS.RankingSeasonNumber
					AND SP.PlayerID					=  PSS.PlayerID
					AND PSS.AccumulatedPrimaryScore >= @rankingMinimumPrimaryScore
			INNER JOIN dbo.PlayerSeasonScoreLog	AS PSSL
					ON PSS.LastModificationLogID	= PSSL.LogID
			LEFT OUTER JOIN dbo.BlackList		AS BL
					ON SP.PlayerID = BL.PlayerID AND BL.PlayerType = @playerType
			WHERE	SP.RankingSeasonNumber	= @RankingSeasonNumber
			AND		SP.Job					= @Job
			AND		BL.PlayerID				IS NULL
			ORDER BY PSS.AccumulatedPrimaryScore DESC, PSS.AccumulatedSecondaryScore DESC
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
