-- ===========================================================
-- Title		:	usp_InsertBlackList
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- History		:	2016.03.21 Modified for new field(ExpiredTime(datetime) on BlackList Table) by Yoonshik Choo (soulmate@ncsoft.com)
-- ===========================================================
CREATE PROC dbo.usp_InsertBlackList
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
		IF	(		ISNULL(@PlayerID,	-1)		< 1
				OR	ISNULL(@PlayerType,	-1)		< 1
			)
			RAISERROR(N'invalid parameter, playerId:0x%I64X, playerType:%d', 16, @ERR_FAILURE, @PlayerID, @PlayerType);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN
		
		BEGIN
			MERGE	dbo.BlackList Target
			USING	(VALUES	(@PlayerID, @PlayerType)
					)Source	(PlayerID, PlayerType)
			ON	Target.PlayerID = Source.PlayerID AND Target.PlayerType	= Source.PlayerType
			WHEN NOT MATCHED THEN
					INSERT	(PlayerID, PlayerType, RegistrationTime, ExpirationTime)
					VALUES	(Source.PlayerID, Source.PlayerType, GETDATE(), 
						(
							SELECT MAX(EndTime)
							FROM dbo.RankingSeason AS RS
								INNER JOIN dbo.SeasonPlayer AS SP
									ON RS.RankingSeasonNumber = SP.RankingSeasonNumber
							WHERE SP.PlayerID = @PlayerID
								AND RS.StartTime <= GETDATE()
								AND RS.EndTime >= GETDATE()
						)
					);
			IF	(@@ROWCOUNT != 1 )
			RAISERROR(N'already exists black list, playerId:0x%I64X, playerType:%d', 16, @ERR_FAILURE, @PlayerID, @PlayerType);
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
