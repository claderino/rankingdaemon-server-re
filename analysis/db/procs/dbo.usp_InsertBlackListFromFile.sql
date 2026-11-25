-- ===========================================================
-- Title		:	usp_InsertBlackListFromFile
-- Author		:	Yoon-Shik Choo (soulmate@ncsoft.com)
-- Create date	:	2016.03.30
-- Description	:	
-- History		:	
-- ===========================================================
CREATE PROCEDURE dbo.usp_InsertBlackListFromFile
(
	@FileFullPath	NVARCHAR(MAX)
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
		IF	(	ISNULL(@FileFullPath,	'') = ''	)
			RAISERROR(N'invalid parameter, FileFullPath:%s', 16, @ERR_FAILURE, @FileFullPath);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN
		
				BEGIN
					CREATE TABLE #PLAYERS
					(
						PlayerID		BIGINT
					)
					
					DECLARE @BULK_INSERT_SQL NVARCHAR(MAX) 
					SET @BULK_INSERT_SQL = 'BULK INSERT #PLAYERS FROM ''' + @FileFullPath + ''' WITH (FIELDTERMINATOR = '','', ROWTERMINATOR = ''\n'' )'
					
					BEGIN TRY
						EXEC(@BULK_INSERT_SQL)
					END TRY
					BEGIN CATCH
						PRINT 'File(' + @FileFullPath + ') is not valid!!'					
						DROP TABLE #PLAYERS
						ROLLBACK
					END CATCH
					
					EXEC usp_CleanUpBlackList
				
					MERGE	dbo.BlackList Target
					USING	(
								SELECT *
								FROM (
									SELECT 
										PlayerID, 
										1 AS PlayerType,
										(
											SELECT MAX(EndTime)
											FROM dbo.RankingSeason AS RS
												INNER JOIN dbo.SeasonPlayer AS SP
													ON RS.RankingSeasonNumber = SP.RankingSeasonNumber
											WHERE SP.PlayerID = PL.PlayerID
												AND RS.StartTime <= GETDATE()
												AND RS.EndTime >= GETDATE()
										) AS ExpirationTime
									FROM #PLAYERS AS PL
								) AS LIST
								WHERE ISNULL(LIST.ExpirationTime,'1999-01-01') >= GETDATE()
							)Source	(PlayerID, PlayerType, ExpirationTime)
					ON	Target.PlayerID = Source.PlayerID AND Target.PlayerType	= Source.PlayerType
					WHEN NOT MATCHED THEN
							INSERT	(PlayerID, PlayerType, RegistrationTime, ExpirationTime)
							VALUES	(Source.PlayerID, Source.PlayerType, GETDATE(), Source.ExpirationTime);
					
					SELECT CAST(@@ROWCOUNT AS VARCHAR(50)) + ' out of ' + CAST((SELECT COUNT(*) FROM #PLAYERS) AS VARCHAR(50)) + ' added on black list'
				
					DROP TABLE #PLAYERS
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
