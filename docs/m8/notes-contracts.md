# M8: contracts (decision `d.contracts`)

**Decided 2026-12-24 (the user): real contracts for the best-known players, a flatter formula for the rest, and 2026-27's real cap.**
Written that day without the game or the `m8` branch at hand. Figures for the placeholder come from main's `ratings.py` and `build.py`
formula on `rosters/2026-27/facts.json`; `m8` rates players by the game's own formula, so its numbers will differ.

## Where it stands

- **Done, without the game:**
  - `rosters/2026-27/contracts.json`: 213 players. The top 150 by our level, 14 big contracts the level misses (Huberdeau, Nurse,
    Hamilton), six from the first sample below, and 43 drawn at random from everyone else. 10 have an extension that starts in
    2027-28, 9 are on entry-level deals.
  - `scripts/roster/contracts.py`: gives every rostered player a contract, his own if we know it, and fits each club between floor
    and cap. Tested on main's ratings and clubs. `build.py` doesn't call it yet.
- **Left, on `m8`:** the edits below, then the game's cap table, then the checks at the end.

### What `contracts.py` does

1. **His own contract** when the file has it. When it has ended, his extension; when that has too, the build names him.
2. **Entry-level** when his age and first NHL or AHL season say so. Right for 213 of the 214 players looked up. The miss is Nikishin.
3. **Everyone else** gets the median pay of the nine known players nearest in overall and age, and the seasons left of one of them.
   Nothing is fitted to our ratings, so `m8`'s need no refit.
4. **Each club** is brought between $77.0M and $103.9M by moving only the third kind. 13 clubs need it on main's ratings: Dallas
   comes down from $120.9M, Vancouver up from $75.4M.

### The edits in `m8`'s `scripts/roster/build.py`

Written from the parts of `m8` that sessions on the PC have shown. The body of its `contract()` wasn't among them: if it also
sets `yearufa`, keep that line (birth year + 27, for free agents too).

- **Below `from tdb import Database`:** `import contracts  # noqa: E402`
- **Delete** `PAYROLL` with its comment, `MIN_SALARY`, the whole `fit_payrolls()` and its call `bd.fit_payrolls()` in `build()`.
- **Replace the whole `contract()`** with:

```python
    def contract(self, p: Player, r: int, team_row: int | None):
        if team_row is None:
            self.no_contract(r)
            return
        b, c = self.bio, self.deals[p.facts["nhl_id"]]
        dollars, seasons = c.extension or (0, 0)
        b.set(r, "contractdollars", c.dollars // contracts.STEP)
        b.set(r, "contractlength", c.seasons)
        b.set(r, "contractstatus", 1)
        b.set(r, "contractismultiyear", 1 if c.seasons > 1 else 0)
        b.set(r, "contractis2way", 1 if c.kind == "entry" else 0)
        b.set(r, "contractneedsentrylevel", 0)
        b.set(r, "extensiondollars", dollars // contracts.STEP)
        b.set(r, "extensionlength", seasons)
```

- **In `build()`:** a parameter `known: dict` after `formulas`. Above `for t in NHL_ROWS:` (the loop with `choose`), `clubs = {}`.
  In that loop, below `free.extend(rest)`, `clubs[keep[0].facts["team"]] = keep`. Above `# Bio and ratings for everyone.`,
  `bd.deals = contracts.sign(clubs, known, facts["season"], report)`.
- **In `main()`:** an option `--contracts` (default `REPO / "rosters" / "2026-27" / "contracts.json"`), read like the facts and passed
  to `build()` after `formulas`. A community roster of another season uses the same file for its prices.
- **In the docstring,** the last bullet (contracts are a placeholder) goes.

Don't build a roster with this before the game's cap is moved: under the game's own 2015-16 cap ($71.4M) every club would be over it.

## The choice

| Option | What the player sees | Work |
|---|---|---|
| Cap, floor and minimum only | Real limits, made-up contracts: stars too dear, depth too cheap, the wrong free agents every summer | Smallest |
| **About 150 by hand, formula for the rest** | The contracts people know are right, and stars reach free agency in the right summer | About 150 lookups, then small upkeep as players sign |
| The game's own default | Not measured. It prices by rating, like the placeholder | None |

The top 150 hold about 58% of the placeholder's payroll.

## How wrong the placeholder is

Against the first 170 looked up: off by $3.2M a year on average, by more than $4M for 58 of them, and the length is off by two
seasons or more for 103.

**The new way, on players it wasn't told about** (each left out in turn):

| | Placeholder | `contracts.py` |
|---|---|---|
| 43 ordinary players drawn at random: pay off by, on average | $1.18M | $1.03M |
| The same: too low or too high overall | $0.69M too low | $0.06M too high |
| The same: length exactly right | 11 | 18 |
| All 204 known, entry-level aside: pay off by, on average | not measured | $1.5M |
| Contracts that end in 2027, of 682 | 88 | 215 (in the random sample, 18 of 43 do) |

So the real gain is the 213 real contracts, the entry-level deals and a summer with enough free agents. For an ordinary player the
pay is still a guess, a little better than before. More lookups are the only thing that helps there.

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

## How the 213 were looked up

- **One or more web searches a player,** two outlets that agree on dollars and length, and the last season worked out from the signing
  date. Every link in the file came up in a search whose summary gives the figure. Most linked pages weren't opened.
- **Checked again on their own:** Carlsson, Bedard, Gauthier, Makar and Celebrini, and whether O'Reilly, Hofer, Faulk and Kucherov
  have signed since. They haven't, as far as the news shows.
- **Weakest figures:** Brady Tkachuk ($57.5M over seven years, entered as the reported "about $8.2M"), Jarvis ("about $7.42M", as part of
  it is deferred), Schaefer's entry-level $975,000. Several clubs don't publish the money, so a reporter's figure stands there.
- **Thin money figures among the 43:** Stenberg and Bonk (as signed: their hit fell a little when the start slid), Minten (one
  outlet), Hyry ($875,000 or $900,000), and Moore and Wallinder, whose news stories credit a contract site. Donovan's money wasn't
  found, so he isn't in the file. Bonuses for performance are left out: Burns and Giroux can earn well over what stands there.
- **Will change:** the contracts that end in 2027 with nothing signed after them, Quinn Hughes, Kucherov, Crosby and Jason Robertson
  among them. Seattle's and Vegas's players aren't looked up: they are free agents until M9.

## 2026-27's limits

| | 2026-27 | Later | Source |
|---|---|---|---|
| Cap | $104.0M | $113.5M in 2027-28 (projected in 2025), $127.5M in 2028-29 (first estimate, September 2026) | [NHL](https://www.nhl.com/news/nhl-nhlpa-announce-team-payroll-range-for-2026-27-season), [theScore](https://thescore.com/nhl/news/3205832), [The Hockey News](https://thehockeynews.com/news/latest-news/report-nhl-salary-cap-expected-to-skyrocket-in-2028-29-season) |
| Floor | $76.9M | $83.9M in 2027-28 (projected in 2025) | the same pages |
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

## To check in the game

- **The cap by year, first:** `82BBCAE8`, `82BBCBB8`, values at `0x83A15268`, switch at `0x83A14D82` (POST-1.0-PLAN.md, unverified). What
  does a franchise in 2026-27 use today, and does the cap grow in later seasons? The table above has the real years to put in.
- **`contractdollars`** is 13 bits of $5,000, so it goes up to $40.9M: enough. Does `contractlength` hold 8?
- **Extensions** go into `extensiondollars` and `extensionlength`, which the game is said to move into the contract at rollover. But
  `82AFC708` extends a contract by raising `contractlength` alone (notes-ratings.md). Celebrini after the first rollover settles it:
  five seasons at $18.8M.
- **The first summer:** about 215 contracts end. Are the clubs able to fill their rosters under the cap?
