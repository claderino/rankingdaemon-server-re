-- ===========================================================
-- Title		:	usp_LoadSeasonResultSchedule
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.usp_LoadSeasonResultSchedule
(
	  @RankingSeasonNumber		INT
)
AS
BEGIN
	SET NOCOUNT, XACT_ABORT ON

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
			RAISERROR(N'invalid initial parameter, rankingSeasonNumber:%d', 16, @ERR_FAILURE, @RankingSeasonNumber);
		
		BEGIN
			SELECT	SRS1.RankingSeasonNumber, SRS1.RankingResultScheduleNumber, SRS1.RankingResultScheduleName,
					SRS1.RankingResultDetermineTime, ISNULL(SRS2.RankingResultDetermineTime, S.ResultExpirationTime) AS RankingResultExpirationTime,
					SRS1.RankingResultRewardDataGroupID, SRS1.IsFinalityResult
			FROM	dbo.RankingSeason S
			INNER JOIN dbo.RankingSeasonResultSchedule SRS1
					ON S.RankingSeasonNumber = SRS1.RankingSeasonNumber
			LEFT OUTER JOIN dbo.RankingSeasonResultSchedule SRS2
					ON SRS1.RankingSeasonNumber = SRS2.RankingSeasonNumber AND SRS1.RankingResultScheduleNumber + 1 = SRS2.RankingResultScheduleNumber
			WHERE S.RankingSeasonNumber = @RankingSeasonNumber AND S.SeasonState = 2
			ORDER BY SRS1.RankingSeasonNumber, SRS1.RankingResultScheduleNumber;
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
