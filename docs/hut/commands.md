# HUT's CardHouse commands: who sends them, what comes back, what we need (M7 W1-B)

Written 2026-12-20 for M7's wave 1 (task W1-B in [M7-PLAN.md](../M7-PLAN.md)). Static work: the
recompiled code, the guest image, and the server logs of earlier runs. Nothing here was run.

Confidence: **H** (high) is read straight from the code or a live log; **M** (medium) is a
reading of the code that one more step could still change; **L** (low) is a guess, and says so.

## The short version

- **The component has 93 commands, not 90.** getCommandName (`0x82FCDF90`) also names
  `debugMatchStatus` (0x271C), `debugResetUserBonusAwards` (0x271D) and `doAdminTask` (0x271E).
  `tools/blaze_commands.py` stops after 0x44D and misses them. (H)
- **The game can send only 75 of them.** Each command it sends has a proxy method that calls
  BlazeSDK's `sendRequest` (`0x824D0428`) with the component id and the command number. There are
  75 such proxies for CardHouse (`0x82FA50C8`-`0x82FA8820`). The other 18 have no proxy and no
  request or reply class in the image, so the game can't send them. (H)
- **Three request functions in HUT's layer aren't CardHouse.** `0x82FB81E8` sends
  OsdkDynamicMessaging (0x8CA) command 2, its `getConfig`. `0x82FC8418` and `0x82FC1788` send
  GameManager (4) commands 13 and 14 (`StartMatchmaking`, `CancelMatchmaking`), for head-to-head.
  So CardHouse 0x0002 `debugGetRandomCards` is never sent. (H)
- **Demo mode answers 34 commands** (the list is below, "demo y"). (H)
- **A match against the CPU is played against another player's downloaded squad.**
  `SquadSearch` and `SquadLoad` are sent only by `DownloadRosterHelper`, which reports
  `CardsOfflineTeamDownloadSuccess` or `...Fail` to the front end. After the match the same helper
  sends `playedGameReward` with the opponent's id. So the match needs an opponent squad made of
  real cards: the catalog is needed before the first match, not only for packs. (M)
- **The game works out the coin reward itself.** The end-of-match screen builds the coin
  breakdown in the client (bonuses, multipliers for difficulty, reliability and tournaments:
  `0x82F863D8`, `0x82FE8718`). `playGame`'s request carries `CRED` (the coins earned) and `PGMR`
  (the result). The reply sends back only the new balance (`CRED`), `BNUS` and `TRPH`. (M)
- **`getGameRewards` isn't HUT's.** Its only callers are the online seasons and seasonal play
  screens (`IONFEINTERFACE::COnlineSeasons`). (H)

## How a request travels (all H unless marked)

1. **Flash front end → an Ion adapter.** HUT's screens call native methods on Ion adapters:
   `CCardsMyClubIonAdapter`, `CCardsSquadManagementIonAdapter`, `CCardsStoreManagerIonAdapter`,
   `CCardsModeIonAdapter`, `CCardsTournamentIonAdapter`, `CCardsGameHubIonAdapter` and others
   (created by `0x82AD8918`). Some flows go through helpers instead: `CPlayGameHelper`,
   `DownloadRosterHelper`, `CChangeCardHelper`, `ChangePlayerInjuryHelper`, `CCreditsHelper`,
   `PlayAFriendHelper`, `TrnmntHelper`, `UpdateGamerDataHelper`, `CollectionHelper`.
2. **→ the CardsModule.** The callers fetch the module from the global at `0x83BFDB70` (its
   virtual slot 1) and call a slot of `CardsModule`'s vtable (`0x82101A58`). Each slot queues a
   small named task (`DeckReq`, `StartMode`, `SquadSave`, …), which runs HUT's request function.
3. **→ HUT's request function** (`0x82FB7F68`-`0x82FC8F40`). It gets the CardHouse component
   (`0x82FB7E50`), builds the request, and either:
   - in demo mode (`0x82F73250` true), builds the reply locally ("DemoResponse") and schedules
     the callback with it; or
   - calls the proxy, passing its reply callback.
4. **The reply callback** (`0x82FA99D0`-`0x82FC8B88`) matches the job against a table of 10
   requests in flight (`+8204`, 12 bytes each), reads the reply, and calls the common completion
   `0x82F8F368`, which calls the requester's own callback with the error code.

**Errors.** In every callback, a non-zero error skips the reply entirely. `0x82F8F368` then:
- for `0x40050000`, `0x80040000`, `0x80060000`, `0x40010000`, `0x800E0000` (SDK and framework
  errors) and `CARDHOUSE_ERR_DATABASE_ERROR` (`0x012C0864`), calls `0x82F8F2D8`, which asks the
  connection module (`'cnnc'`) to drop the connection (code `0x40060000`). That ends the online
  session. (M: what the user sees then isn't traced);
- for any other error, calls the requester's callback with it. Where an adapter handles it, it
  sends a `EVENT_CARDS_..._FAILURE` or `Cards...Fail` event to the front end (M), with the error's
  name from `0x82F95520`. An error without a name there is sent as `NO_INFO`, the same text as a
  success, and the login script goes by the text alone (H).

The component's own errors (from its getErrorName, `0x82FCE680`) include `NO_PLAYER_INFO`,
`NOT_ENOUGH_CREDITS`, `NO_CARD_EXISTS`, `UNASSIGNED_FULL`, `PACK_LIMIT_REACHED`,
`DELETE_LAST_SQUAD`, `EMPTY_RESULT`, `NOT_ELIGIBLE_ERROR`, `NO_TOURNAMENT_DATA` and the trade
errors. These are the errors our server can send on purpose; anything else is safer as an
empty reply.

**Empty replies.** A reply with no members decodes to the class defaults (0, empty string, empty
list, or the table default where there is one). What that does is in the table, per command.

**Versions.** Many replies carry `VER` (VersionInfo: `VGEN`, `VESC`, `VUNA`). The callbacks
treat -1 as "unchanged" and store any other value (seen in `deckInfo`'s and `playGame`'s
callbacks). An empty reply therefore sets them to 0. (M)

## The table

Columns:
- **Reads:** the reply members the callback reads, and the functions it hands the reply to (3
  levels deep, `out/hut-w1b/reads.py`). `X[]` is a list; its elements aren't followed (W1-A has
  CardData). "none" means the callback is the shared `0x82FAA3B0`, which only passes the error on.
  "copied" means the callback copies the whole reply into the module; who reads the copy later
  isn't traced.
- **Sender:** the adapter or helper whose call reaches the command, and the screen or flow where
  that is clear. "Not found" means no caller was found through the module's getter; it may still
  be reached another way.
- **Demo:** y if demo mode answers it locally.

### Sent by the game (75)

| Id | Name | Request → reply | Sender | Reads | Empty reply / error | Demo | Tier | Evidence, confidence |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| 0x0004 | debugCreateCards | DebugCreateCardsRequest → DebugCreateCardsResponse | Not found (module slot 528) | CDGN | Not checked | n | off | Debug. Proxy `0x82FA8768`. H |
| 0x0065 | login | LoginRequest → LoginResponse | `StartMode` task, when HUT opens (`0x82F93EF0`) | UID, NAME, ABBR, BNUS, RWRD, TNOW, CVER[], DRRC, DRRW, DRRL, DRRO, TRBS, COND, DLRW | Empty: UID 0 goes into every later request; HUT still opens (run 30). The success handler (`0x82FA1DA0`) picks `EVENT_CARDS_LOGIN_SUCCESS` or `..._NEW_USER_SUCCESS` | y | P0 | Live, first request. H |
| 0x0066 | logout | LogoutRequest → NumericResponse | `EndMode` task, leaving HUT (`0x82F93F98`) | none | Error code only | y | P0 | Static. H |
| 0x0067 | gamerSetInfo | GamerSetInfoRequest → NumericResponse | MyClub adapter, `UpdateGamerDataHelper`; at HUT entry | none | Error code only | y | P0 | Live, 6th request. H |
| 0x0068 | gamerGetInfo | GamerGetInfoRequest → GamerGetInfoResponse | `RequestGamerCustomInfo`: MyClub adapter, `UpdateGamerDataHelper`, the login helper (`0x82FA2E20`, free gold pack); at HUT entry | UID, INFO (GamerInfo: every member but SPBT) | Empty: no team name; the server stores what `gamerSetInfo` sends (hut.py) | y | P0 | Live, 3rd. H |
| 0x006A | getConfig | GetConfigRequest → GetConfigResponse | Card bridge (`0x82F945B8`); at entry and on each menu visit | CFGL[] (up to 144 64-bit values) | Empty: the 144-value table at module `+0x1CD20` is all 0; the menu still opens (replies2). Values 126, 127 and 129 are copied on at once. What they mean is open | y | P0 | Live. Callback `0x82FAA0F8`. H (meaning L) |
| 0x006C | resetUser | ResetUserRequest → NumericResponse | MyClub adapter (`DeleteUser`) | none | Error code only | y | P1 | Deletes the HUT user; ours would wipe the save. H |
| 0x012D | deckInfo | DeckInfoRequest → DeckInfoResponse | `DeckReq`: card bridge (3 places), `CPlayGameHelper` (post-match, `0x82F96788`); at entry and each menu visit | UID, VER, GEN.CRED, GEN.STAT[], UCDL[], ECDL[], DUPU[], DUPE[], AHST[], ECNT, MSRC, AMSG, ACID, STHP, STRW (not RATE, EXPL) | Empty: 0 coins, no cards. The coins on the menu come from GEN.CRED | y | P0 | Live. Callback `0x82FB01B0`. H |
| 0x012E | updateCredits | UpdateCreditsRequest → UpdateCreditsResponse | Card bridge (4 places, vtable `0x82103D78`), `CCreditsHelper` (mode adapter) | CRED, PENT | Not checked | n | P1 | Request has CMD, CRED, PTYP, CNID, CNCA: a coin transaction. Guess: buying with coins. M (purpose L) |
| 0x012F | completion | CompletionRequest (DU) → NumericResponse | Not found (slot 48) | none | Error code only | n | P1 | Purpose unknown. Answer empty. L |
| 0x0130 | moveCard | MoveCardRequest → MoveCardResponse | Card bridge (`0x82F946D0`) | CID, POS, DECK, VER | Not checked | n | P1 | Moves a card between piles. M |
| 0x0131 | playGame | PlayGameRequest → PlayGameResponse | `CPlayGameHelper` (`0x82F968C8`): at match start (`STAT` 1, `0x82FCC478`) and at the end (`STAT` 2, `CPlayGameHelper::PostData`, `0x82FDC100`) | VER, CRED, BNUS, TRPH (not GTIC, PRES) | Empty: VGEN 0 is "changed", so the callback stores CRED 0 as the balance (guess: shows 0 coins until the next deckInfo). TRPH set fires a trophy event | y | P0 | Static. The request carries CRED (the coins earned), PGMR (result 1-5), ACID[] (card ids), score, OT, QUIT, DISC. H (STAT meaning M) |
| 0x0132 | playedGameReward | PlayedGameRewardRequest → none (empty class) | `DownloadRosterHelper`, from `PostData` after a match against a downloaded squad | none | Error code only | n | P0 | OID = opponent, RES = result, SKIL = difficulty. M |
| 0x0133 | assignCards | AssignCardsRequest → AssignCardsResponse | MyClub adapter (`AssignMultipleCardRequest`) | VER | Not checked | y | P1 | Moves several cards (LIST of AssignCardCard). M |
| 0x0134 | storePlayAFriendGame | StorePlayAFriendGameRequest → none (empty class) | `PlayAFriendHelper`, from `PostData` | none | Error code only | n | off | Friends. H |
| 0x0135 | getFriendHistory | GetFriendHistoryRequest → GetFriendHistoryResponse | `PlayAFriendHelper` | HIST[] | Not checked | n | off | Friends. H |
| 0x0136 | getFriendGameList | GetFriendGameListRequest (by name) → GetFriendGameListResponse | `PlayAFriendHelper`; failure posts `CardsGetFriendGameListFail` | LIST[] | Not checked | n | off | Friends. H |
| 0x0137 | changePlayerInjury | ChangePlayerInjuryRequest → none (empty class) | `ChangePlayerInjuryHelper`, reached from game code (`0x82A0EB88`) | none | Error code only | n | P0 | Guess: an injury during the match. Empty reply is all it needs. M |
| 0x0138 | getPersistenceInfo | GetPersistenceInfoRequest → GetPersistenceInfoResponse | Persistence rewards (`0x82FCCD70`): rewards earned in other modes | VLUE, EST | Not checked | n | P1 | Strings `PERSISTENCE_INFO_*`. M |
| 0x0191 | createPack | CreatePackRequest → CreatePackResponse | `CreateCardPack` (card bridge, 2 places) and `CreateCardPack2` (MyClub); also at HUT entry | NUM, CDAT[], DUPL[], VER, PCNT (not PKTY, PROM) | Empty: a pack with no cards; HUT still opens (replies2). Success posts `EVENT_CARDS_CREATE_CARD_PACK_SUCCESS` | y (one of its two functions) | P0 | Live, 5th (PTYP, FVTM 15). H |
| 0x0192 | viewCards | ViewCardsRequest → ViewCardsResponse | MyClub adapter | CDAT[], AHST[] | Not checked | y | P1 | Cards by id. H |
| 0x0193 | discardCard | DiscardCardRequest → DiscardCardResponse | Card bridge (`0x82F94630`) | CRED, VER, CID | Not checked | n | P1 | Quick sell: the request carries CRED (the value). M |
| 0x0194 | consumeCard | ConsumeCardRequest → ConsumeCardResponse | Card bridge (`0x82F94550`) | VER | Not checked | n | P1 | Uses up a consumable. M |
| 0x0195 | applyCard | ApplyCardRequest → ApplyCardResponse | Card bridge (`0x82F94818`) | CID, CDAT[] | Not checked | y | P1 | Applies a card (contract, training, …) to others (CIDT). M |
| 0x0196 | changePlayers | ChangePlayersRequest (CARD: CardData[]) → ChangePlayersResponse | `CChangeCardHelper` (`ChangeCardData`), from `0x82FEAB40` (`NewLineupChangeNotification`), which runs at HUT entry, after card actions, and from the lineup | PLRS[] | Guess: empty is enough (PLRS only) | y | P0 | The client sends changed CardData. M |
| 0x0197 | stickerBookCard | StickerBookCardRequest → StickerBookCardResponse | MyClub adapter (2 places) | CRED, VER.VGEN | Not checked | n | P1 | Puts a card in the collection. M |
| 0x0198 | staffBonus | StaffBonusRequest → StaffBonusResponse | MyClub adapter; at HUT entry | SDAT (StaffBonusInfo, all 22 members) | Empty: all bonuses 0; HUT opens (replies2) | y | P0 | Live, 9th. H |
| 0x0199 | applySalaryCap | ApplySalaryCapRequest → ApplySalaryCapResponse | Card bridge (`0x82F948B0`) | none | Error code only | y | P1 | H |
| 0x019A | SetSpecialReward | SetSpecialRewardRequest (by name) → SetSpecialRewardResponse | Persistence rewards (`0x82FCCB60`, 4 callers): scenario-mode rewards | copied | Not checked | n | P1 | Strings `TXT_GRANT_SCENARIO_MODE_REWARDS`. M |
| 0x019B | removeCard | RemoveCardRequest (by name) → RemoveCardResponse | `CollectionHelper` (`0x82FA3488`) | CDAT[] | Posts `EVENT_CARDS_REMOVE_CARD_FAILURE` | n | P1 | H |
| 0x02BD | isStart | ISStartRequest → ISStartResponse | Card bridge, `ISSellCard` | none | Error code only | n | P2 | Lists a card for sale (CID, CRED, PRD, RESV). H |
| 0x02BE | isSearch | ISSearchRequest → ISSearchResponse | Card bridge (2 places); on each menu visit | SRES[], TOTC | Empty: no results; the menu stays up (replies2, unanswered) | y (empty) | P2 | Live (menu). Empty reply is enough for P0. H |
| 0x02BF | isViewTrade | ISViewTradeRequest → ISViewTradeResponse | Card bridge | INFO (ISTradeInfo, all, with its CardData), CRED | Not checked | n | P2 | H |
| 0x02C0 | isOfferTrade | ISOfferTradeRequest → ISOfferTradeResponse | Card bridge, `ISMakeOffer` | none | Error code only | n | P2 | H |
| 0x02C1 | isGetOffers | ISGetOffersRequest → ISGetOffersResponse | Card bridge | TOTC, LIST[] | Not checked | n | P2 | H |
| 0x02C2 | isAdminOffer | ISAdminOfferRequest → ISAdminOfferResponse | Card bridge (2 places) | none | Error code only | n | P2 | Accepts or turns down an offer. M |
| 0x02C3 | SquadLoad | SquadLoadRequest → SquadLoadResponse | `DownloadRosterHelper` only (`0x82FA3140`, `0x82FA3200`), from the mode adapter | everything (with MNGR, a CardData) | Guess: an empty squad fails the download (`CardsOfflineTeamDownloadFail`) | n | P0 | Loads the opponent's squad. Own squads use SquadLoadActive. M |
| 0x02C4 | SquadSave | SquadSaveRequest → SquadSaveResponse | Squad management adapter (2), MyClub; at entry when there's no squad | SQID | Empty: SQID 0 | y | P0 | Live. H |
| 0x02C5 | SquadList | SquadListRequest → SquadListResponse | Squad management adapter; at entry | SQDS[], ACTV | Empty: no squad, so the game builds one (stickerBookSearch, SquadSave, SquadList), and loops while that stays empty (run 30) | y | P0 | Live, 2nd. H |
| 0x02C6 | SquadRename | SquadRenameRequest → SquadSaveResponse | Not found (slot 592) | SQID | Not checked | n | P1 | H |
| 0x02C7 | SquadLoadActive | SquadLoadActiveRequest → SquadLoadActiveResponse | `CPlayGameHelper`, `CChangeCardHelper`; at entry and each menu visit | TUID, SQAD (SquadLoadResponse, all), ACTV[], AHST[] | Not checked with an empty squad | y | P0 | Live. H |
| 0x02C8 | SquadDelete | SquadDeleteRequest → none (empty class) | Squad management adapter | none | Error code only (`DELETE_LAST_SQUAD` exists) | n | P1 | H |
| 0x02C9 | SquadSearch | SquadSearchRequest → SquadSearchResponse | `DownloadRosterHelper` only (`0x82F97038`), from the mode adapter | RTLT[] (SquadSearchResult) | Guess: no result, no opponent | n | P0 | Finds opponent squads (NAME, TOR, MAXN). M |
| 0x0320 | stickerBookStats2 | StickerBookStats2Request → StickerBookStats2Response | MyClub adapter (2) | STAT[], TTLS[], ACHV[] | Not checked | y | P1 | Collection totals. H |
| 0x0321 | stickerBookStats | StickerBookStatsRequest → StickerBookStatsResponse | Not found (slot 244) | STAT (StickerBookStats, 19 members) | Not checked | n | P1 | Posts `EVENT_CARDS_STICKER_BOOK_STATS_SUCCESS`. H |
| 0x0322 | stickerBookSearch | StickerBookSearchRequest → StickerBookSearchResponse | MyClub adapter (`0x82F8BCE8`), `0x82FA3E38`; at entry (building a squad) and in the collection | SRES[], AHST[] | Empty: no cards | y | P0 | Live, 10th. H |
| 0x0323 | activateCard | ActivateCardRequest → ActivateCardResponse | MyClub adapter (`EVENT_CARDS_ACTIVATE_CARD_*`) | CID | Posts the failure event | n | P1 | H |
| 0x0324 | isWatchList | ISWatchListRequest → ISWatchListResponse | MyClub adapter; each menu visit | SRES[], TOTC | Empty: the menu stays up (replies2) | n | P2 | Live. Empty reply is enough for P0. H |
| 0x0325 | isWatchTrade | ISWatchTradeRequest → ISWatchTradeResponse | MyClub adapter | none | Error code only | n | P2 | H |
| 0x0326 | isRemoveWatch | ISRemoveWatchRequest → ISRemoveWatchResponse | MyClub adapter | none | Error code only | n | P2 | H |
| 0x0327 | storeGetPackGroups | StoreGetPackGroupsRequest (no members) → StoreGetPackGroupsResponse | Not found (slot 492) | PGPS[] | Not checked | n | P1 | H |
| 0x0328 | storeGetPackTypes | StoreGetPackTypesRequest → StoreGetPackTypesResponse | Store adapter | PTPS[], FRPK, FLDS[], SVTM | Not checked | n | P1 | The store's packs. H |
| 0x032A | storePackQuantities | StorePackQuantitiesRequest → StorePackQuantitiesResponse | Store adapter | PQTL[] | Not checked | n | P1 | Unopened packs per type. M |
| 0x032B | storeConsumePack | StoreConsumePackRequest → none (empty class) | Store adapter | none | Error code only | n | P1 | Opens an owned pack (PTID). M |
| 0x032C | isWatchRemoveGlow | ISWatchRemoveGlowRequest → ISWatchRemoveGlowResponse | MyClub adapter | none | Error code only | n | P2 | H |
| 0x032D | storeCheckEntitlement | StoreCheckEntitlementRequest → StoreCheckEntitlementResponse | Not found (slot 508) | HAS | Not checked | n | off | An entitlement (bought content) check. Answer HAS 0 if it comes. M |
| 0x0330 | getHutUserInfo | unnamed (not in the image) → GetHutUserInfoResponse | Not found (slot 364); events `EVENT_CARDS_GET_HUT_USER_INFO_*` | copied | Posts the failure event | n | P1 | M |
| 0x0331 | getDailyRewardsInfo | GetDailyRewardsInfoRequest (no members) → GetDailyRewardsInfoResponse | `0x82FA3348` (`LOAD_DAILY_REWARD_*`) | RWDS[] | Posts `LOAD_DAILY_REWARD_FAILURE` | n | P1 | H |
| 0x0385 | tournamentList | TournamentListRequest (no members) → TournamentListResponse | Not found (slot 280) | TRNS[], TNOW | Not checked | y | P1 | The demo's is one 16-team knockout. H |
| 0x0387 | tournamentSaveData | TournamentSaveDataRequest → TournamentSaveDataResponse | Offline: MyClub adapter (`CardsTournamentSaveOfflineDataRequest`). Online: not found | offline none; online NUT | Error code only (offline) | y (offline) | P1 | The server keeps a blob (DATA). H |
| 0x0388 | tournamentLoadData | TournamentLoadDataRequest → TournamentLoadDataResponse | Offline: MyClub adapter; posts `EVENT_CARDS_LOAD_TOURNAMENT_SUCCESS`. Online: not found | DATA | Not checked | y (offline) | P1 | H |
| 0x038A | trnmntsList | TrnmntsListRequest → TrnmntsListResponse | `TrnmntHelper` (`TOURNAMENT_SPECIFIC_LIST`) | copied | Posts the failure event | y | P1 | H |
| 0x038B | trnmntDetails | unnamed (guess: TrnmntEligibilityRequest's shape) → TrnmntDetailsResponse | Not found (slot 304) | copied | Not checked | n | P1 | L |
| 0x038C | trnmntEligibility | TrnmntEligibilityRequest → TrnmntEligibilityResponse | `TrnmntHelper` (`TOURNAMENT_CHECK_ELIGIBILITY`) | copied | Posts the failure event with a message | y (empty) | P1 | H |
| 0x038D | trnmntGames | unnamed → TrnmntGamesResponse | Not found (slot 320) | copied | Not checked | n | P1 | L |
| 0x0390 | trnmntStatus | unnamed → TrnmntStatusResponse | Not found (slot 312) | copied | Not checked | y | P1 | L |
| 0x0391 | trnmntCategories | TrnmntCategoriesRequest → TrnmntCategoriesResponse | `TrnmntHelper` (`TOURNAMENT_TYPES_LIST`) | copied | Posts the failure event | y | P1 | H |
| 0x0392 | trnmntEnter | TrnmntEnterRequest → TrnmntEnterResponse | `TrnmntHelper` (`TOURNAMENT_ENTER`) | copied | Posts the failure event | y | P1 | H |
| 0x0394 | trnmntsUpcoming | TrnmntsUpcomingRequest → TrnmntsUpcomingResponse | `TrnmntHelper`, from the game hub adapter (`EVENT_CARDS_GAMEHUB_UPCOMING_*`); each menu visit | copied | Empty: the menu's "Upcoming Tournament" panel is empty; the menu stays up (replies2) | y (empty) | P0 | Live. Empty reply is enough. H |
| 0x03E8 | matchRegisterStart | MatchRegisterStartRequest → MatchRegisterStartResponse | `CPlayGameHelper` at match start (`0x82FCC478`); MyClub adapter | ID (stored at module `+0x6D4C0`) | Empty: ID 0. Guess: later sent back as matchRegisterFinish's ID | y | P0 | Demo answers ID 100,000,000. H |
| 0x03E9 | matchRegisterFinish | MatchRegisterFinishRequest → NumericResponse | `CPlayGameHelper::PostData` after the match | none | Error code only | y | P0 | Carries score, OT, QUIT, DISC, opponent name. The demo keeps the score for the team record. H |
| 0x03EA | userReliabilityInfo | UserReliabilityInfoRequest → UserReliabilityInfoResponse | `UpdateReliabilityInfo`: `CPlayGameHelper` (2), MyClub; at entry and each menu visit | OID, REL, MST, MFI, DISC | Guess: REL 0 lowers the reliability coin multiplier | y | P0 | Live. H |
| 0x03EB | purchaseInfo | PurchaseInfoRequest (ACTN) → NumericResponse | Not found (slot 344) | none | Error code only | n | off | Real-money purchases. M |
| 0x044D | getGameRewards | GetGameRewardsRequest → GetGameRewardsResponse | `IONFEINTERFACE::COnlineSeasons` and the seasonal play screens, not HUT | copied | Not checked | y (empty) | off | Online seasons. H |
| 0x271D | debugResetUserBonusAwards | DebugResetUserBonusAwardsRequest → none | Not found (slot 536) | none | Error code only | n | off | Not one of the 90 (see above). H |

"by name" means the request is built by the caller and passed in; the class is the one its name
says. "empty class" means the class exists in the image with no members.

### Never sent: no proxy, no classes (18)

The game has no proxy method for these, and no request or reply class. It can't send them, and
the server never needs to answer them. Tier **off** for all. (H)

| Id | Name | Note |
| --- | --- | --- |
| 0x0001 | poke | Debug |
| 0x0002 | debugGetRandomCards | Debug. `0x82FA52F0` looks like its proxy but is OsdkDynamicMessaging's getConfig |
| 0x0003 | debugCard | Debug |
| 0x0069 | webLogin | Web login |
| 0x00CB | timerEvent | Server-side |
| 0x0329 | storeRefresh | Server-side (guess) |
| 0x032E | cardsRefresh | Server-side (guess) |
| 0x032F | configRefresh | Server-side (guess) |
| 0x0332 | storePackRewards | Server-side (guess) |
| 0x0386 | tournamentRefresh | Server-side (guess) |
| 0x0389 | tournamentCreateTrophyCard | Server-side (guess) |
| 0x038E | trnmntStart | Server-side (guess) |
| 0x038F | trnmntGamePlayed | Server-side (guess) |
| 0x0393 | trnmntGameStarted | Server-side (guess) |
| 0x03E6 | debugChangeTournamentDB | Debug |
| 0x03E7 | debugTournamentListDB | Debug |
| 0x271C | debugMatchStatus | Debug; not in the 90 |
| 0x271E | doAdminTask | Admin; not in the 90 |

## Tiers, and why

- **P0** (22 commands): everything HUT sends from opening to its menu (seen live: 15 kinds),
  plus the match. The match part is static, so its order is a reading of the code. (`isSearch`
  and `isWatchList` are P2, but P0 answers them empty: they come on every menu visit.)
  - Some P0 commands need only an empty reply: `isSearch`, `isWatchList`, `trnmntsUpcoming`
    (seen live), and `logout`, `playedGameReward`, `matchRegisterFinish`, `changePlayerInjury`,
    `gamerSetInfo` (the reply has no data).
  - The ones that need real data: `login` (UID), `SquadList`/`SquadSave`/`SquadLoadActive` (the
    squad), `deckInfo` (coins, cards), `stickerBookSearch` (cards for the first squad),
    `SquadSearch`/`SquadLoad` (an opponent), `playGame` (the new balance).
- **P1** (the rest of single-player HUT): the store and packs, the collection, card actions,
  squads beyond the active one, offline and single-player tournaments, daily and persistence
  rewards. Each is answered by a screen, not by the match.
- **P2** (simulated): the auction house, the `is*` commands. Two of them (`isSearch`,
  `isWatchList`) come on every menu visit, so P0 answers them empty.
- **off:** friends (`storePlayAFriendGame`, `getFriendHistory`, `getFriendGameList`), seasonal
  play (`getGameRewards`), real money (`purchaseInfo`, `storeCheckEntitlement`), debug, and the 18
  commands the game can't send. Head-to-head matchmaking is GameManager's, not CardHouse's.

## P0, in the order a session sends them

Opening HUT (seen live, runs replies1-2 and the 2026-12-20 hut-switches runs; H):

1. `login` 0x65
2. `SquadList` 0x2C5
3. `gamerGetInfo` 0x68
4. `deckInfo` 0x12D
5. `createPack` 0x191
6. `gamerSetInfo` 0x67
7. `getConfig` 0x6A
8. `userReliabilityInfo` 0x3EA
9. `staffBonus` 0x198
10. `stickerBookSearch` 0x322 (only while there's no squad)
11. `SquadSave` 0x2C4 (only while there's no squad)
12. `SquadList` 0x2C5
13. `SquadLoadActive` 0x2C7

HUT's menu, each time it shows (H): `deckInfo`, `getConfig`, `SquadLoadActive`,
`trnmntsUpcoming` 0x394, `isSearch` 0x2BE, `deckInfo`, `isWatchList` 0x324,
`userReliabilityInfo`.

A match against the CPU (static; M, the order L):

14. `SquadSearch` 0x2C9: the opponent list (`DownloadRosterHelper`).
15. `SquadLoad` 0x2C3: the opponent's squad.
16. `matchRegisterStart` 0x3E8 and `playGame` 0x131 (`STAT` 1), at kickoff (`0x82FCC478`).
17. In the match, maybe: `changePlayerInjury` 0x137.
18. After it (`CPlayGameHelper::PostData`): `playGame` 0x131 (`STAT` 2, the coins earned),
    `matchRegisterFinish` 0x3E9, `playedGameReward` 0x132 (opponent, result, difficulty).
19. Back to the menu: `changePlayers` 0x196 (pending card changes), `deckInfo` 0x12D (from
    `CPlayGameHelper`), `SquadLoadActive` 0x2C7, `userReliabilityInfo` 0x3EA, then the menu's
    requests again.
20. Leaving HUT: `logout` 0x66.

## What demo mode's local replies hold

The 34 commands demo mode answers, and the reply members its builder writes
(`out/hut-w1b/writes.py`, 2 levels deep). These say what each reply must hold at least. (H)

| Command | Builder | Writes |
| --- | --- | --- |
| login | `0x82F8B0C0` | UID, NAME, ABBR, BNUS, RWRD, CVER[] |
| logout, gamerSetInfo, resetUser, matchRegisterFinish | `0x82F83240`, `0x82F78028`, `0x82F7B4B8`, `0x82F78220` | NUM (0). matchRegisterFinish also records the score |
| gamerGetInfo | `0x82F77F30` | UID, INFO (all of GamerInfo) |
| getConfig | `0x82F89900` | CFGL[] |
| deckInfo | `0x82F87680` | UID, VER, GEN.CRED, GEN.STAT[], RATE, ECNT (no card lists) |
| playGame | `0x82F8A4D8` | VER, CRED, GTIC, PRES, BNUS, TRPH |
| assignCards | `0x82F7B520` | VER |
| createPack | `0x82F8B1D0` | NUM, CDAT[], VER, PKTY, PCNT |
| viewCards | `0x82F8A1F0` | CDAT[] |
| applyCard | `0x82F8A610` | UID, CID, CDAT[] |
| changePlayers | `0x82F89990` | VAL |
| staffBonus | `0x82F78130` | SDAT (all) |
| applySalaryCap | `0x82F782B0` | UID, PID, SAL |
| SquadSave | `0x82F7B5F0` | SQID |
| SquadList | `0x82F8A410` | SQDS[], ACTV |
| SquadLoadActive | `0x82F8B2C8` | TUID, SQAD (SQID, CHNG, NAME, PLRS[], RTNG, CHEM, FORM, LINE[]), ACTV[] |
| stickerBookSearch | `0x82F8A2D0` | SRES[] |
| stickerBookStats2, tournamentSaveData, getGameRewards | `0x82F8B988`, `0x82F78378`, `0x82F78278` | nothing (an empty reply) |
| tournamentList | `0x82F8B460` | TRNS[], TNOW |
| tournamentLoadData | `0x82F783E8` | DATA |
| trnmntsList | `0x82F8B3B8` | TNLT[] |
| trnmntStatus | `0x82F78318` | TWON |
| trnmntCategories | `0x82F8B328` | TCTS[] |
| trnmntEnter | `0x82F8A718` | TNGL[], TPGS |
| matchRegisterStart | `0x82F781D0` | ID = 100,000,000 |
| userReliabilityInfo | `0x82F780A8` | UID, REL, MST, MFI, DISC |
| isSearch, trnmntEligibility, trnmntsUpcoming | none | the reply is an empty object |

## What changes the plan

- **The first match needs a catalog.** If the vs-CPU match is against a downloaded squad (M),
  `SquadSearch` must return at least one result and `SquadLoad` a full squad of CardData (20
  players, 59 line slots, as `SquadSave` sends). The slice can't skip cards. A squad built from
  the player's own cards, or a stock team generated from the roster, would do as the opponent.
- **The reward is the client's sum.** The server adds `PlayGameRequest.CRED` to the balance and
  sends the new total back. Our recipe can scale or cap it, but the breakdown screen shows the
  game's own numbers.
- **`getConfig`'s 144 values probably feed that sum** (multipliers, prices). With an empty list
  they're all 0, and the menu still works. Their meaning decides how much the economy is ours.
- **The server must echo `VER`.** Replies set the versions; -1 means unchanged. A server that
  keeps its own versions and sends them back avoids zeroing them.

## Open questions

1. Is every single-player HUT match against a downloaded squad? Does any path play a stock NHL
   team? Seen: SINGLE PLAYER sends `SquadSearch` and `SquadLoad` (`hut-in-c4`, `kit-m7-new`);
   slice.md "The opponent" has the stock teams.
2. What `SquadSearch`'s `TOR` and `MAXN` mean, and what the game does with an empty `RTLT`
   (`CardsOfflineTeamDownloadFail`, and then what).
3. Does kickoff wait for `matchRegisterStart` and `playGame`'s replies? An error there may end
   the online session (the disconnect path above).
4. What the 144 `CFGL` values are. The game copies values 126, 127 and 129 somewhere at once.
5. `playGame`'s `ACID` list (card ids sent with the match): are contracts used up on the server
   (W1-A's `CardData` contract fields)?
6. Which commands are the single-player tournaments: the offline blob ones (`tournamentList`,
   `tournamentSaveData`/`LoadData` offline) or `trnmnt*`, or both?
7. Callers weren't found for 15 slots: `completion`, `stickerBookStats`, `tournamentList`, the
   online tournament save and load, `trnmntDetails`, `trnmntStatus`, `trnmntGames`,
   `purchaseInfo`, `getHutUserInfo`, `storeGetPackGroups`, `storeCheckEntitlement`,
   `SquadRename`, and the two debug ones. They may be reached without the module getter.
8. The SDK error codes that drop the connection (`0x40050000` and the rest) aren't named here.

## How it was worked out

The scripts are in `out/hut-w1b/` (scratch, not in the repo):
- `mkasm.py` flattens the recompiled code's disassembly comments into `asm.txt`, one line per
  instruction with its address; `lib.py`, `refs.py` index functions, constants, callers.
- `proxies.py`: every caller of `sendRequest` with its command number (`proxies.txt`).
- `classes_of.py`: each proxy's job and reply class (the job's vtable slot 6 creates the reply);
  `layout.py`: inline struct classes from the constructors.
- `hutlayer.py`, `chain.py`, `vcalls.py`, `senders.py`: HUT's request functions, their tasks,
  the module slots and who calls them.
- `reads.py`, `allreads.py`: reply members read; `writes.py`: what demo builders write.
