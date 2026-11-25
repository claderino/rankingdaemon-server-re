-- ===========================================================
-- Title		:	umsp_InsertRankingSeason
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.umsp_InsertRankingSeason
(
	  @RankingSeasonName			NVARCHAR(128),
	  @SeasonContentsType			SMALLINT,
	  @SeasonContentsScheduleNumber	INT,
	  @PlayerType					SMALLINT,
	  @RankingMinimumPrimaryScore	BIGINT,
	  @StartTime					DATETIME,
	  @EndTime						DATETIME,
	  @ResultExpirationTime			DATETIME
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
		IF	(		ISNULL(@RankingSeasonName,				N'')			= N''
				OR	ISNULL(@SeasonContentsType,				-1)				<= 0
				OR	ISNULL(@SeasonContentsScheduleNumber,	-1)				<= 0
				OR	ISNULL(@PlayerType,						-1)				<= 0
				OR	ISNULL(@StartTime,						'1970-01-01')	<= GETDATE()
				OR	ISNULL(@EndTime,						'1970-01-01')	<= GETDATE()
				OR	ISNULL(@ResultExpirationTime,			'1970-01-01')	<= GETDATE()
				OR	@StartTime												>  @EndTime
				OR	@EndTime												>  @ResultExpirationTime
			)
		BEGIN
			DECLARE @startTimeStr				VARCHAR(23) = CONVERT(VARCHAR(23), @StartTime, 121),
					@endTimeStr					VARCHAR(23) = CONVERT(VARCHAR(23), @EndTime, 121),
					@resultExpirationTimeStr	VARCHAR(23)	= CONVERT(VARCHAR(23), @ResultExpirationTime, 121);
			
			RAISERROR(	N'invalid parameter, rankingSeasonName:%s, seasonContentsType:%d, seasonContentsScheduleNumber:%d, playerType:%d, startTime:%s, EndTime:%s, resultExpirationTime:%s',
						16, @ERR_FAILURE, @RankingSeasonName, @SeasonContentsType, @SeasonContentsScheduleNumber, @PlayerType, @StartTimeStr, @EndTimeStr, @ResultExpirationTimeStr);
		END

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN

		BEGIN
			INSERT	dbo.RankingSeason
					(RankingSeasonName, SeasonContentsType, SeasonContentsScheduleNumber, PlayerType,
					 RankingMinimumPrimaryScore, StartTime, EndTime, ResultExpirationTime,
					 SeasonState, SeasonStateModificationTime, RegistrationTime)
			VALUES	(@RankingSeasonName, @SeasonContentsType, @SeasonContentsScheduleNumber, @PlayerType,
					 @RankingMinimumPrimaryScore, @StartTime, @EndTime, @ResultExpirationTime,
					 1, GETDATE(), GETDATE());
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
