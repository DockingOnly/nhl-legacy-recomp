# M8: contracts (decision `d.contracts`)

**Decided 2026-12-24 (the user): real contracts for the best-known players, a flatter formula for the rest, and 2026-27's real cap.**
Written that day without the game or the `m8` branch at hand. Figures for the placeholder come from main's `ratings.py` and `build.py`
formula on `rosters/2026-27/facts.json`; `m8` rates players by the game's own formula, so its numbers will differ.

## Where it stands

- **Done:** `rosters/2026-27/contracts.json`, 170 players: the top 150 by our level, 14 big contracts the level misses (Huberdeau, Nurse,
  Hamilton) and six from the sample below. 8 have an extension that starts in 2027-28, 2 are on entry-level deals.
- **Left, on `m8`:**
  1. `build.py` reads the file (`contractdollars`, `contractlength`, the extension fields) and reports how many it used.
  2. Everyone else gets the formula, refitted on these 170 with `m8`'s levels. On main's levels the best fit is close to a straight
     line (power 0.9, now 2.6).
  3. `fit_payrolls` squeezes only the formula's contracts, never the real ones. Dallas alone has $82M in nine players.
  4. The game's cap, floor and minimum become 2026-27's, so the dollars on screen are the real ones.

| Option | What the player sees | Work |
|---|---|---|
| Cap, floor and minimum only | Real limits, made-up contracts: stars too dear, depth too cheap, the wrong free agents every summer | Smallest |
| **About 150 by hand, formula for the rest** | The contracts people know are right, and stars reach free agency in the right summer | About 150 lookups, then small upkeep as players sign |
| The game's own default | Not measured. It prices by rating, like the placeholder | None |

The top 150 hold about 58% of the placeholder's payroll.

## How wrong the placeholder is

Against all 170: off by $3.2M a year on average, by more than $4M for 58 of them, and the length is off by two seasons or more for
103. The formula alone, refitted, still misses by $1.7M (each tenth left out in turn). 26 of the 170 contracts end in 2027.

The first look, before the decision:

16 rostered players drawn at random (seed 20261224): 10 of the top 150 by our level, 6 of the other 540. Placeholder dollars are
scaled from the disc's $69M cap to $104M. "Left" counts seasons, 2026-27 included.

| Player | Real | Placeholder | Left | Placeholder | Source |
|---|---|---|---|---|---|
| Kaprizov, MIN | $17.0M | $14.8M | 8 | 4 | [NHL.com](https://www.nhl.com/news/kirill-kaprizov-signs-eight-year-136-million-contract-with-minnesota-wild) |
| McDavid, EDM | $12.5M | $17.4M | 2 | 4 | [Oilers](https://www.nhl.com/oilers/news/release-oilers-sign-mcdavid-to-two-year-extension) |
| Aho, CAR | $9.75M | $14.5M | 6 | 4 | [Hurricanes](https://www.nhl.com/hurricanes/news/canes-continue-building-for-the-future-by-locking-in-aho-long-term-345442120) |
| Dobson, MTL | $9.5M | $9.3M | 7 | 4 | [NHL.com](https://www.nhl.com/news/noah-dobson-traded-to-canadiens-by-islanders-gets-eight-year-contract) |
| Konecny, PHI | $8.75M | $11.5M | 7 | 4 | [Flyers](https://www.nhl.com/flyers/news/flyers-sign-forward-travis-konecny-to-an-eight-year-extension) |
| Forsberg, NSH | $8.5M | $13.4M | 4 | 2 | [Predators](https://www.nhl.com/predators/news/nashville-predators-sign-filip-forsberg-to-eight-year-68-million-contr-334911156) |
| Raddysh, TOR | $8.5M | $9.4M | 8 | 4 | [TSN](https://www.tsn.ca/nhl/article/maple-leafs-to-acquire-raddysh-in-sign-and-trade-with-lightning-reaching-eight-year-deal/) |
| Byfield, LAK | $6.25M | $7.1M | 3 | 3 | [Kings](https://nhl.com/kings/news/kings-sign-quinton-byfield-to-five-year-contract) |
| Nichushkin, CBJ | $6.125M | $7.8M | 4 | 2 | [NBC Sports](https://www.nbcsports.com/nhl/news/blue-jackets-acquire-winger-valeri-nichushkin-in-a-trade-with-the-avalanche) |
| Forsling, FLA | $5.75M | $6.4M | 6 | 4 | [TSN](https://www.tsn.ca/nhl/florida-panthers-extend-gustav-forsling-on-eight-year-46m-deal-1.2086191) |
| Wedgewood, COL | $2.5M | $6.5M | 1 | 1 | [TSN](https://www.tsn.ca/nhl/article/avs-ink-wedgewood-to-one-year-25m-extension/) |
| DeAngelo, NYI | $4.5M | $4.1M | 2 | 4 | [TSN](https://www.tsn.ca/nhl/article/islanders-re-sign-d-deangleo-to-two-year-9-million-deal/) |
| Voronkov, CBJ | $4.175M | $1.9M | 1 | 4 | [Blue Jackets](https://www.nhl.com/bluejackets/news/blue-jackets-sign-dmitri-voronkov-to-two-year-contract) |
| Vladar, PHI | $3.35M | $1.7M | 1 | 4 | [ESPN](https://africa.espn.com/nhl/story/_/id/45633991/flyers-reach-2-year-deal-goaltender-dan-vladar) |
| Robertson, PIT | $3.25M | $1.2M | 2 | 3 | [Penguins](https://www.nhl.com/penguins/news/penguins-sign-forward-nick-robertson-to-a-two-year-contract) |
| Beauvillier, WSH | $2.75M | $1.2M | 1 | 4 | [Capitals](https://www.nhl.com/capitals/news/capitals-re-sign-anthony-beauvillier) |

- **Dollars:** off by $2.2M on average. The top 150 come out $2.2M too dear, the others $1.2M too cheap: the curve is too steep.
- **Years:** right for 2 of 16, off by two seasons or more for 13. Age alone doesn't give a contract's length.
- **A refit alone doesn't fix it:** the same formula fitted to these 16 still misses by $1.9M (each player left out in turn).
- **All 16 could be sourced,** one web search each, so the rest were looked up the same way.

## How the 170 were looked up

- **One or more web searches a player,** two outlets that agree on dollars and length, and the last season worked out from the signing
  date. Every link in the file came up in a search whose summary gives the figure. Most linked pages weren't opened.
- **Checked again on their own:** Carlsson, Bedard, Gauthier, Makar and Celebrini, and whether O'Reilly, Hofer, Faulk and Kucherov
  have signed since. They haven't, as far as the news shows.
- **Weakest figures:** Brady Tkachuk ($57.5M over seven years, entered as the reported "about $8.2M"), Jarvis ("about $7.42M", as part of
  it is deferred), Schaefer's entry-level $975,000. Several clubs don't publish the money, so a reporter's figure stands there.
- **Will change:** 18 contracts end in 2027 with nothing signed after them, Quinn Hughes, Kucherov, Crosby and Jason Robertson among them.

## 2026-27's limits

| | 2026-27 | Later | Source |
|---|---|---|---|
| Cap | $104.0M | $113.5M in 2027-28 (projected in 2025) | [NHL](https://www.nhl.com/news/nhl-nhlpa-announce-team-payroll-range-for-2026-27-season), [theScore](https://thescore.com/nhl/news/3205832) |
| Floor | $76.9M | | the same NHL page |
| Most for one player | $20.8M (20% of the cap) | | [The Hockey News](https://thehockeynews.com/news/latest-news/nhls-maximum-allowed-player-salary-surpasses-20-million-in-2026-27) |
| Minimum salary | $850,000 | $900,000, $950,000, $1M in 2029-30 | [NHL](https://www.nhl.com/news/nhl-new-collective-bargaining-agreement-details) |
| Longest new contract | 7 years with the same club, 6 with another | | the same page |

Contracts signed before September 16, 2026 can have 8 years, as Kaprizov's and Raddysh's do.

## Where the figures may come from

- **CapWages: no.** [Its terms](https://capwages.com/terms-of-service) bar scraping, building "a database or dataset" from its contract
  records, and copying its data without asking.
- **PuckPedia and Spotrac: no.** Both refuse automated reads, so their terms weren't read. The plan already keeps contract sites out.
- **Wikipedia: no use.** Its 2026-27 free agent table has date, player and clubs, but no length or money.
- **Club announcements and news, read by hand: yes.** A salary and an end date are facts, and each row links where it was read.
- **No script over NHL.com's stories.** [Its terms](https://www.nhl.com/info/terms-of-service) bar "unauthorized automated means to compile
  information". The same clause may cover `fetch_facts.py`, which reads the NHL's public but undocumented API: worth a look
  before 1.0, as the plan calls that source clean.

## To check in the game, before building this

- `contractdollars` is 13 bits of $5,000, so it goes up to $40.9M: enough. Does `contractlength` hold 8?
- The cap by year: `82BBCAE8`, `82BBCBB8`, values at `0x83A15268`, switch at `0x83A14D82` (POST-1.0-PLAN.md, unverified). What does a
  franchise in 2026-27 use today, and does the cap grow in later seasons?
- `fit_payrolls` still has to hold every club between floor and cap. With real contracts, list the clubs it had to change.
- Extensions already signed (Vladar: five years at $5.5M from 2027-28) fit `extensiondollars` and `extensionlength`, which the game
  moves into the contract at rollover.
