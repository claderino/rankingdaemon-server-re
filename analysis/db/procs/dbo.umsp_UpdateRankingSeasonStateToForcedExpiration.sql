-- ===========================================================
-- Title		:	umsp_UpdateRankingSeasonStateToForcedExpiration
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.11.13
-- Description	:	
-- ===========================================================
CREATE PROC dbo.umsp_UpdateRankingSeasonStateToForcedExpiration
(
	@RankingSeasonNumber	INT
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
		IF	(ISNULL(@RankingSeasonNumber, -1) < 1)
			RAISERROR(N'invalid parameter, rankingSeasonNumber:%d', 16, @ERR_FAILURE, @RankingSeasonNumber);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN

		BEGIN
			DECLARE @currentTime	DATETIME = GETDATE();
			
			UPDATE	dbo.RankingSeason
			SET		SeasonState					= 3,
					SeasonStateModificationTime	= @currentTime
			WHERE	RankingSeasonNumber = @RankingSeasonNumber
			AND		SeasonState			= 2
			AND		StartTime			<= @currentTime
			AND		EndTime				> @currentTime;
			IF	(@@ROWCOUNT != 1)
			RAISERROR(N'fail to update ranking season state, rankingSeasonNumber:%d', 16, @ERR_FAILURE, @RankingSeasonNumber);					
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
