-- ===========================================================
-- Title		:	umsp_InsertRankingSeasonResultSchedule
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.umsp_InsertRankingSeasonResultSchedule
(
	@RankingSeasonNumber			INT,
	@RankingResultScheduleNumber	SMALLINT,
	@RankingResultScheduleName		NVARCHAR(128),
	@RankingResultDetermineTime		DATETIME,
	@RankingResultRewardDataGroupID	SMALLINT,
	@IsFinalityResult				BIT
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
		IF	(		ISNULL(@RankingSeasonNumber,			-1)				< 1
				OR	ISNULL(@RankingResultScheduleNumber,	-1)				< 1
				OR	ISNULL(@RankingResultScheduleName,		N'')			= N''
				OR	ISNULL(@RankingResultRewardDataGroupID,	-1)				< 1
				OR	ISNULL(@RankingResultDetermineTime,		'1970-01-01')	<= GETDATE()
				OR	(@RankingResultDetermineTime IS NOT NULL								AND RIGHT(CONVERT(CHAR(23), @RankingResultDetermineTime, 121), 6) != '00.000')
			)
		BEGIN
			DECLARE @rankingResultDetermineTimeStr VARCHAR(23) = CONVERT(VARCHAR(23), @RankingResultDetermineTime, 121);
			
			RAISERROR(	N'invalid parameter, rankingSeasonNumber:%d, rankingResultScheduleNumber:%d, rankingResultScheduleName:%s, rankingResultDetermineTime:%s, rankingResultRewardDataGroupId:%d',
						16, @ERR_FAILURE, @RankingSeasonNumber, @RankingResultScheduleNumber, @RankingResultScheduleName, @rankingResultDetermineTimeStr, @RankingResultRewardDataGroupID);
		END

		IF	(EXISTS (	SELECT	TOP 1 1
						FROM	dbo.RankingSeasonResultSchedule
						WITH	(READUNCOMMITTED)
						WHERE		(RankingSeasonNumber = @RankingSeasonNumber AND RankingResultScheduleNumber = @RankingResultScheduleNumber)
								OR	(RankingSeasonNumber = @RankingSeasonNumber AND RankingResultDetermineTime	= @RankingResultDetermineTime)
								OR	(RankingSeasonNumber = @RankingSeasonNumber AND RankingResultScheduleNumber < @RankingResultScheduleNumber AND RankingResultDetermineTime >= @RankingResultDetermineTime)
								OR	(@IsFinalityResult = 1 AND RankingSeasonNumber = @RankingSeasonNumber AND IsFinalityResult = @IsFinalityResult)
					)
			)
			RAISERROR(	N'invalid season schedule, rankingSeasonNumber:%d, rankingResultScheduleNumber:%d',
						16, @ERR_FAILURE, @RankingSeasonNumber, @RankingResultScheduleNumber);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN

		BEGIN
			INSERT	dbo.RankingSeasonResultSchedule
					(RankingSeasonNumber, RankingResultScheduleNumber, RankingResultScheduleName, RankingResultDetermineTime, RankingResultRewardDataGroupID, IsFinalityResult)
			VALUES	(@RankingSeasonNumber, @RankingResultScheduleNumber, @RankingResultScheduleName, @RankingResultDetermineTime, @RankingResultRewardDataGroupID, @IsFinalityResult);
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
