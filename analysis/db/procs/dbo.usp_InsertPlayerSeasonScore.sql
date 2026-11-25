-- ===========================================================
-- Title		:	usp_InsertPlayerSeasonScore
-- Author		:	Youngsu Cho (zerosu@ncsoft.com)
-- Create date	:	2015.08.31
-- Description	:	
-- ===========================================================
CREATE PROC dbo.usp_InsertPlayerSeasonScore
(
	@RankingSeasonNumber			INT,
	@RequestID						BIGINT,
	@RequestTime					DATETIME,
	@SeasonContentsType				SMALLINT,
	@SeasonContentsScheduleNumber	INT,
	@PlayerID						BIGINT,
	@PlayerType						SMALLINT,
	@PlayerName						NVARCHAR(32),
	@DefaultPrimaryScore			BIGINT,
	@PrimaryScore					BIGINT,
	@SecondaryScore					BIGINT,
	@WorldID						SMALLINT,
	@Job							SMALLINT,
	@GuildID						BIGINT,
	@GuildName						NVARCHAR(32),
	@LogSummary						NVARCHAR(400),
	@LastModificationLogID			BIGINT			OUTPUT,
	@AccumulatedPrimaryScore		BIGINT			OUTPUT,
	@AccumulatedSecondaryScore		BIGINT			OUTPUT,
	@IsBlack						BIT				OUTPUT
)
AS
BEGIN
	SET NOCOUNT, XACT_ABORT ON

	DECLARE	@INIT_TRANCOUNT		INT	= @@TRANCOUNT,
			-- Error Code
			@ERR_SUCCESS		INT = 0,
			@ERR_FAILURE		INT = 1,
			@ERR_ALREADY_EXISTS	INT = 2;

	SELECT	@LastModificationLogID		= 0,
			@AccumulatedPrimaryScore	= @DefaultPrimaryScore + @PrimaryScore,
			@AccumulatedSecondaryScore	= @SecondaryScore,
			@IsBlack					= 0;

	BEGIN TRY
		-- Transaction validity check
		IF	(@@NESTLEVEL = 1 AND @INIT_TRANCOUNT > 0)
			RAISERROR(N'invalid initial transaction, init trancount:%d', 16, @ERR_FAILURE, @INIT_TRANCOUNT);

		-- Parameter validity check
		IF	(		ISNULL(@RankingSeasonNumber,			-1)				< 1
				OR	ISNULL(@RequestID,						-1)				< 1
				OR	ISNULL(@RequestTime,					'1970-01-01')	= '1970-01-01'
				OR	ISNULL(@SeasonContentsType,				-1)				< 1
				OR	ISNULL(@SeasonContentsScheduleNumber,	-1)				< 1
				OR	ISNULL(@PlayerID,						-1)				< 1
				OR	ISNULL(@PlayerType,						-1)				< 1
				OR	ISNULL(@PlayerName,						N'')			= N''
				OR	ISNULL(@DefaultPrimaryScore,			-1)				< 0
				OR	@PrimaryScore											IS NULL
				OR	@SecondaryScore											IS NULL
				OR	ISNULL(@WorldID,						-1)				< 1
				OR	ISNULL(@Job,							-1)				< 1
				OR	(@GuildName												IS NOT NULL		AND @GuildName	= N'')
				OR	(@LogSummary											IS NOT NULL		AND @LogSummary	= N'')
		)
		BEGIN
			DECLARE @requestTimeStr VARCHAR(23) = CONVERT(VARCHAR(23), @RequestTime, 121);
			RAISERROR(N'invalid parameter, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:%s, seasonContentsType:%d, seasonContentsScheduleNumber:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:0x%I64X, primaryScore:0x%I64X,, secondaryScore:0x%I64X,, worldId:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s',
						16, @ERR_FAILURE, @RankingSeasonNumber, @RequestID, @requestTimeStr, @SeasonContentsType, @SeasonContentsScheduleNumber, @PlayerID, @PlayerType, @PlayerName, @DefaultPrimaryScore, @PrimaryScore, @SecondaryScore, @WorldID, @Job, @GuildID, @GuildName, @LogSummary);
		END
		
		IF	(EXISTS(SELECT TOP 1 1 FROM dbo.PlayerSeasonScoreLog WITH(READUNCOMMITTED) WHERE RequestID = @RequestID AND RankingSeasonNumber = @RankingSeasonNumber))
			RAISERROR(N'request is already exists, rankingSeasonNumber:%d, requestId:0x%I64X, requestTime:%s, seasonContentsType:%d, seasonContentsScheduleNumber:%d, playerId:0x%I64X, playerType:%d, playerName:%s, defaultPrimaryScore:0x%I64X, primaryScore:0x%I64X,, secondaryScore:0x%I64X,, worldId:%d, job:%d, guildId:0x%I64X, guildName:%s, logSummary:%s',		
						16, @ERR_ALREADY_EXISTS, @RankingSeasonNumber, @RequestID, @requestTimeStr, @SeasonContentsType, @SeasonContentsScheduleNumber, @PlayerID, @PlayerType, @PlayerName, @DefaultPrimaryScore, @PrimaryScore, @SecondaryScore, @WorldID, @Job, @GuildID, @GuildName, @LogSummary);

		IF	(@INIT_TRANCOUNT = 0)
			BEGIN TRAN

		BEGIN
			SELECT	@IsBlack = 1
			FROM	dbo.BlackList
			WITH	(READUNCOMMITTED, FORCESEEK)
			WHERE	PlayerID = @PlayerID AND PlayerType = @PlayerType;
		
			DECLARE @LastModificationTime	DATETIME	= GETDATE();
					
			INSERT	dbo.PlayerSeasonScoreLog(
					RankingSeasonNumber, RequestID, RequestTime, SeasonContentsType, SeasonContentsScheduleNumber, PlayerID, PlayerName,
					DefaultPrimaryScore, PrimaryScore, SecondaryScore, WorldID, Job, GuildID, GuildName, LogSummary, RegistrationTime)
			VALUES	(
					@RankingSeasonNumber, @RequestID, @RequestTime, @SeasonContentsType, @SeasonContentsScheduleNumber, @PlayerID, @PlayerName,
					@DefaultPrimaryScore, @PrimaryScore, @SecondaryScore, @WorldID, @Job, @GuildID, @GuildName, @LogSummary, @LastModificationTime);
			SET		@LastModificationLogID = SCOPE_IDENTITY();
			
			MERGE	dbo.SeasonPlayer AS Target
			USING	(
						VALUES
							(@RankingSeasonNumber, @PlayerID, @PlayerName, @WorldID, @Job, @GuildID, @GuildName)
					)	AS Source
							(RankingSeasonNumber, PlayerID, PlayerName, WorldID, Job, GuildID, GuildName)
			ON		Target.RankingSeasonNumber = Source.RankingSeasonNumber AND Target.PlayerID = Source.PlayerID
			WHEN MATCHED THEN 
					UPDATE
					SET
							PlayerName	= CASE WHEN		Target.PlayerName	!= Source.PlayerName	THEN Source.PlayerName	ELSE Target.PlayerName END,
							WorldID		= CASE WHEN		Target.WorldID		!= Source.WorldID		THEN Source.WorldID		ELSE Target.WorldID END,
							Job			= CASE WHEN		Target.Job			!= Source.Job			THEN Source.Job			ELSE Target.Job END,
							-------------------------------------------------------------------------------------------------------------------------------------
							GuildID		= CASE WHEN		(	(Target.GuildID	IS NULL		AND Source.GuildID IS NOT NULL)
														OR	(Target.GuildID	IS NOT NULL	AND Source.GuildID IS NULL)
														OR	(Target.GuildID	IS NOT NULL	AND Source.GuildID IS NOT NULL	AND Target.GuildID != Source.GuildID)
														)
														THEN Source.GuildID	ELSE Target.GuildID END,
							-------------------------------------------------------------------------------------------------------------------------------------
							GuildName	= CASE WHEN		(	(Target.GuildName IS NULL		AND Source.GuildName IS NOT NULL)
														OR	(Target.GuildName IS NOT NULL	AND Source.GuildName IS NULL)
														OR	(Target.GuildName IS NOT NULL	AND Source.GuildName IS NOT NULL	AND Target.GuildName != Source.GuildName)
														)
														THEN Source.GuildName	ELSE Target.GuildName END
							-------------------------------------------------------------------------------------------------------------------------------------
			WHEN NOT MATCHED THEN
					INSERT
						(RankingSeasonNumber, PlayerID, PlayerName, WorldID, Job, GuildID, GuildName)
					VALUES
						(Source.RankingSeasonNumber, Source.PlayerID, Source.PlayerName, Source.WorldID, Source.Job, Source.GuildID, Source.GuildName);
			
			MERGE	dbo.PlayerSeasonScore AS Target  
			USING	(
						VALUES
							(@RankingSeasonNumber, @PlayerID, @DefaultPrimaryScore, @PrimaryScore, @SecondaryScore,
							 @LastModificationLogID, @RequestTime)
					) AS Source
							(RankingSeasonNumber, PlayerID, DefaultPrimaryScore, PrimaryScore, SecondaryScore,
							 LastModificationLogID, LastAccumulationRequestTime)
			ON		Target.RankingSeasonNumber = Source.RankingSeasonNumber AND Target.PlayerID = Source.PlayerID
			WHEN MATCHED THEN
				UPDATE  
				SET		
						@AccumulatedPrimaryScore		= Target.AccumulatedPrimaryScore	+ Source.PrimaryScore,
						@AccumulatedSecondaryScore		= Target.AccumulatedSecondaryScore	+ Source.SecondaryScore,
						AccumulatedPrimaryScore			= Target.AccumulatedPrimaryScore	+ Source.PrimaryScore,
						AccumulatedSecondaryScore		= Target.AccumulatedSecondaryScore	+ Source.SecondaryScore,
						LastModificationLogID			= Source.LastModificationLogID,
						LastAccumulationRequestTime		= Source.LastAccumulationRequestTime
			WHEN NOT MATCHED THEN  
				INSERT (RankingSeasonNumber, PlayerID, AccumulatedPrimaryScore, AccumulatedSecondaryScore,
						LastModificationLogID, LastAccumulationRequestTime)  
				VALUES (Source.RankingSeasonNumber, Source.PlayerID, Source.DefaultPrimaryScore + Source.PrimaryScore, Source.SecondaryScore,
						Source.LastModificationLogID, Source.LastAccumulationRequestTime);  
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
