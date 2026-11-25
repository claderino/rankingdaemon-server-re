-- ===========================================================
-- Title		:	usp_DeleteBlackList
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.usp_DeleteBlackList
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
		IF	(		@PlayerID		<= 0
				OR	@PlayerType		<= 0
			)
			RAISERROR(N'invalid parameter, playerId:0x%I64X, playerType:%d', 16, @ERR_FAILURE, @PlayerID, @PlayerType);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN

		BEGIN
			DECLARE @blackListArcive	TABLE
			(
				PlayerID			BIGINT,
				PlayerType			INT,
				RegistrationTime	DATETIME,
				ExpirationTime		DATETIME
			)
			
			DELETE	dbo.BlackList
			OUTPUT	deleted.PlayerID, deleted.PlayerType, deleted.RegistrationTime, deleted.ExpirationTime
			INTO	@blackListArcive
			WHERE	PlayerID = @PlayerID AND PlayerType = @PlayerType;
			IF	( @@ROWCOUNT != 1)
				RAISERROR(N'not exists black List, playerId:0x%I64X, playerType:%d', 16, @ERR_FAILURE, @PlayerID, @PlayerType);

			INSERT	dbo.BlackListArchive
					(PlayerID, PlayerType, RegistrationTime, ExpirationTime, DeletionTime)
			SELECT	PlayerID, PlayerType, RegistrationTime, ExpirationTime, GETDATE()
			FROM	@blackListArcive;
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
