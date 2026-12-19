using System.Diagnostics;
using System.Text.Json;
using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data.Diagnostics;
using SpaceMMO.Data.Entities;
using SpaceMMO.Data.Progression;
using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Items;
using SpaceMMO.Domain.Progression;
using SpaceMMO.Domain.Quests;
using SpaceMMO.Domain.Universe;

namespace SpaceMMO.Data.Combat;

/// <summary>One hit, as the game server saw it (task 194).</summary>
/// <param name="AttackerCharacterId">Who fired.</param>
/// <param name="TargetCharacterId">Who was hit.</param>
/// <param name="Zone">Where on the body.</param>
/// <param name="Facing">From which side of them.</param>
/// <param name="Position">Where the shot was fired from, in system kilometres: what decides whether it was allowed.</param>
public readonly record struct HitRequest(
    int AttackerCharacterId, int TargetCharacterId, HitZone Zone, HitFacing Facing, SystemPosition Position);

/// <summary>What a hit did, or why it did nothing.</summary>
/// <param name="Refusal">
/// Null for a hit that landed; otherwise <c>self</c>, <c>attacker_dead</c>, <c>target_dead</c>, <c>no_weapon</c>,
/// <c>no_rules</c> or <c>not_allowed</c>.
/// </param>
public sealed record HitResult(
    string? Refusal,
    int Damage,
    int TargetHealth,
    int TargetMaxHealth,
    bool Killed,
    string? WeaponSkillKey,
    long WeaponXp)
{
    public bool Landed => Refusal is null;

    /// <summary>Where the time went in deciding this, for the log (task 198).</summary>
    public HitTiming? Timing { get; init; }

    public static HitResult Refused(string reason) => new(reason, 0, 0, 0, false, null, 0);
}

/// <summary>
/// Where one hit's time went (task 198): a hit took 17–24 ms with the game closed and seconds while it ran.
/// </summary>
/// <param name="Total">From being asked to answering.</param>
/// <param name="Connecting">Opening the connection, from the pool or new.</param>
/// <param name="ReadsBeforeLock">
/// How many of the first <paramref name="RoundTrips"/> were reads made before the lock: what a hit on either
/// character cannot change, which delays this hit and not the ones queued behind it.
/// </param>
/// <param name="LockRoundTrips">
/// How many round trips after those it took to hold both characters' rows. That statement's time is its round trip
/// plus however long another hit on either character kept them.
/// </param>
/// <param name="RoundTrips">Every statement and commit, in order, as long as each took to answer.</param>
public sealed record HitTiming(
    TimeSpan Total, TimeSpan Connecting, int ReadsBeforeLock, int LockRoundTrips, IReadOnlyList<TimeSpan> RoundTrips)
{
    /// <summary>The reads before the lock.</summary>
    public TimeSpan Reading => Sum(RoundTrips.Take(ReadsBeforeLock));

    /// <summary>Taking the pair's lock, waiting included.</summary>
    public TimeSpan Locking => Sum(RoundTrips.Skip(ReadsBeforeLock).Take(LockRoundTrips));

    /// <summary>How many round trips were made holding the lock, which every hit queued behind it waits out.</summary>
    public int HoldingRoundTrips => Math.Max(0, RoundTrips.Count - ReadsBeforeLock - LockRoundTrips);

    /// <summary>The round trips made holding the lock.</summary>
    public TimeSpan Holding => Sum(RoundTrips.Skip(ReadsBeforeLock + LockRoundTrips));

    /// <summary>What is left: the API itself, between one round trip and the next.</summary>
    public TimeSpan Between => Total - Connecting - Reading - Locking - Holding;

    private static TimeSpan Sum(IEnumerable<TimeSpan> spans) =>
        spans.Aggregate(TimeSpan.Zero, (sum, span) => sum + span);
}

/// <summary>The weapon a character would fire: what is in Weapon 1 (task 194).</summary>
/// <param name="Heat">How it heats, or null for a weapon without heat (task 232).</param>
/// <param name="Heavy">Its heavy attack, or null for a weapon without one (task 232).</param>
public sealed record WeaponLoadout(
    long ItemInstanceId, string ItemKey, string Name, string SkillKey, int Damage, int CooldownMs, int RangeMetres,
    WeaponHeatContent? Heat = null, WeaponHeavyContent? Heavy = null);

/// <summary>A character's health now, what they would fire, and how big their stamina pool is.</summary>
/// <param name="Faction">Which side they are on, from their race: what the game server judges a hit by (task 205).</param>
/// <param name="IsProtected">Whether new-player protection still covers them (ADR-0008).</param>
/// <param name="RecentAttacks">
/// Every attack by or on them still inside the retaliation window, so a game server they join knows who may answer
/// whom (ADR-0018). Empty when there is no faction space.
/// </param>
public sealed record CombatStatus(
    int Health, int MaxHealth, DateTimeOffset? LastCombatAt, WeaponLoadout? Weapon, int MaxStamina = StaminaPool.AtLevelOne)
{
    public Faction Faction { get; init; }

    public bool IsProtected { get; init; }

    public IReadOnlyList<RecentAttack> RecentAttacks { get; init; } = [];

    /// <summary>The actives on Q, R and F for the weapon held (task 231), by key; null for an empty one. Always three.</summary>
    public IReadOnlyList<string?> Abilities { get; init; } = new string?[WeaponBuilds.EquippedCount];
}

/// <summary>One attack on record: who, on whom, and when (ADR-0009).</summary>
public sealed record RecentAttack(int AttackerCharacterId, int TargetCharacterId, DateTimeOffset AttackedAt);

/// <summary>
/// One hit the game server decided and applied (ADR-0018, task 205). <paramref name="Damage"/> is what it took off,
/// never more than the target had: what the XP is paid on.
/// </summary>
public sealed record FightReportHit(
    int AttackerCharacterId, int TargetCharacterId, string WeaponSkillKey, int Damage, bool Killed, DateTimeOffset At);

/// <summary>A fighter's health as the game server holds it: as of <paramref name="LastCombatAt"/>.</summary>
public sealed record FightReportFighter(int CharacterId, int Health, DateTimeOffset LastCombatAt);

/// <summary>Someone a creature's kill pays, and the weapon they last hurt it with (task 218).</summary>
public sealed record FightReportPayee(int CharacterId, string WeaponSkillKey);

/// <summary>
/// A creature killed (task 218): which kind, when, and everyone who hurt it since it was last whole. Each is paid the
/// kind's kill XP; how much is content's, never the game server's to say.
/// </summary>
public sealed record FightReportCreatureKill(string CreatureKey, DateTimeOffset At, IReadOnlyList<FightReportPayee> Payees);

/// <summary>A character a creature killed (task 218): a death like any other, with a creature for its killer.</summary>
public sealed record FightReportKilledByCreature(int CharacterId, string CreatureKey, DateTimeOffset At);

/// <summary>
/// Everything a game server's fight did since its last report (ADR-0018 point 3), under the id it gave it.
/// </summary>
public sealed record FightReport(Guid Id, IReadOnlyList<FightReportHit> Hits, IReadOnlyList<FightReportFighter> Fighters)
{
    /// <summary>Creatures killed (task 218).</summary>
    public IReadOnlyList<FightReportCreatureKill> CreatureKills { get; init; } = [];

    /// <summary>Characters killed by creatures (task 218).</summary>
    public IReadOnlyList<FightReportKilledByCreature> KilledByCreatures { get; init; } = [];
}

/// <summary>What a fighter's maximum health is after the report: constitution may have levelled.</summary>
public sealed record FighterAfterReport(int CharacterId, int MaxHealth);

/// <summary>
/// What a report did. <paramref name="Repeat"/> is true for a report whose id had been applied already: nothing was
/// applied again, and the rest is the first answer.
/// </summary>
/// <param name="Unknown">Characters the report named that do not exist, whose parts were left out.</param>
public sealed record FightReportResult(
    bool Repeat, IReadOnlyList<FighterAfterReport> Fighters, IReadOnlyList<int> Deaths, IReadOnlyList<int> Unknown)
{
    /// <summary>
    /// Kinds of creature a kill named that content does not have (task 218), whose kills paid nothing. A death by one
    /// is still recorded: the character is dead whatever killed them.
    /// </summary>
    public IReadOnlyList<string> UnknownCreatures { get; init; } = [];
}

/// <summary>What spending stamina earned (task 101): the XP, and the stamina level and pool it left.</summary>
public sealed record StaminaSpentResult(long XpAwarded, int Level, int MaxStamina);

/// <summary>Where a character came back after dying.</summary>
public sealed record RespawnResult(int StationId, string StationKey, int Health, int MaxHealth);

/// <summary>Thrown when a respawn is asked for and cannot happen.</summary>
public sealed class RespawnException(string message, string reason) : InvalidOperationException(message)
{
    /// <summary><c>not_dead</c>, <c>no_character</c> or <c>no_station</c>.</summary>
    public string Reason { get; } = reason;
}

/// <summary>
/// Hits, health and the attack record (task 194): what the game server reports and what persists.
/// </summary>
/// <remarks>
/// <para>
/// <strong>The game server decides what was hit; this decides what it did</strong> (ADR-0003: persistence lives
/// here, never in UE). The server traces the shot and says who was hit, where and from which side; this judges
/// whether the attack was allowed (<see cref="Pvp.CanAttack"/>), what the weapon in Weapon 1 does, the
/// target's health, the shooter's XP and the attack record that lets the target answer back.
/// </para>
/// <para>
/// <strong>Health is stored as of the last fight</strong> (<see cref="CombatHealth.Current"/>), so both
/// characters' health is written as it stands now before either's last-combat time moves: otherwise the
/// regeneration owed up to this moment would be lost, or granted twice.
/// </para>
/// </remarks>
public sealed class CombatService(SpaceMmoDbContext database)
{
    private readonly SpaceMmoDbContext _database =
        database ?? throw new ArgumentNullException(nameof(database));

    /// <summary>A character's health now and the weapon they would fire.</summary>
    public async Task<CombatStatus?> StatusAsync(
        int characterId, DateTimeOffset now, CancellationToken cancellationToken = default)
    {
        Character? character = await _database.Characters
            .SingleOrDefaultAsync(c => c.Id == characterId, cancellationToken);

        if (character is null)
        {
            return null;
        }

        int max = await MaxHealthAsync(characterId, cancellationToken);
        int health = CombatHealth.Current(character.Health, max, character.LastCombatAt, now);

        // What a game server judging this character's fights needs (task 205): attacks older than the window can no
        // longer license an answer, so they are not sent.
        Rules? rules = await RulesAsync(cancellationToken);
        DateTimeOffset since = rules is null ? DateTimeOffset.MaxValue : now - rules.Space.RetaliationWindow;

        List<RecentAttack> recent = rules is null
            ? []
            : await _database.AttackRecords
                .Where(r => (r.AttackerCharacterId == characterId || r.TargetCharacterId == characterId)
                    && r.AttackedAt >= since)
                .OrderBy(r => r.Id)
                .Select(r => new RecentAttack(r.AttackerCharacterId, r.TargetCharacterId, r.AttackedAt))
                .ToListAsync(cancellationToken);

        WeaponLoadout? weapon = await LoadoutAsync(characterId, cancellationToken);

        var abilities = new string?[WeaponBuilds.EquippedCount];

        if (weapon is not null)
        {
            foreach (var on in await _database.CharacterWeaponNodes
                .Where(n => n.CharacterId == characterId && n.Skill!.Key == weapon.SkillKey && n.EquippedSlot != null)
                .Select(n => new { Slot = n.EquippedSlot!.Value, n.WeaponTreeNode!.Key })
                .ToListAsync(cancellationToken))
            {
                abilities[on.Slot] = on.Key;
            }
        }

        return new CombatStatus(
            health,
            max,
            character.LastCombatAt,
            weapon,
            StaminaPool.Max(await StaminaLevelAsync(characterId, cancellationToken)))
        {
            Faction = Races.FactionFor(character.Race),
            IsProtected = await IsProtectedAsync(characterId, cancellationToken),
            RecentAttacks = recent,
            Abilities = abilities,
        };
    }

    /// <summary>
    /// Awards stamina XP for what the game server says a character spent, sprinting and dodging (ADR-0017, task 101).
    /// </summary>
    /// <returns>What it earned and the pool it leaves, or null if there is no such character.</returns>
    /// <remarks>
    /// <para>
    /// <strong>The game server counts, this awards</strong>, as with hits: the walk model it steps is what spends the
    /// pool, and it reports whole points in batches rather than every frame.
    /// </para>
    /// <para>
    /// <strong>Under the character's lock</strong>, as gathering awards its XP: an award writes the skill's new
    /// total, so two awards to one row at once would lose one. The game server sends one report at a time for a
    /// character; the lock is what makes that not matter.
    /// </para>
    /// <para>
    /// Without a stamina skill in content, or with no rate on it, nothing is earned, and the pool stays level 1's.
    /// </para>
    /// </remarks>
    /// <param name="reportId">
    /// The game server's id for the report (task 203). A report whose id was applied already applies nothing and is
    /// given the first answer, so a report sent again after its answer was lost is awarded once. Null for a caller
    /// that sends none, which is applied every time, as before.
    /// </param>
    /// <exception cref="ArgumentOutOfRangeException">If <paramref name="spent"/> is negative.</exception>
    public async Task<StaminaSpentResult?> SpendStaminaAsync(
        int characterId, int spent, Guid? reportId = null, CancellationToken cancellationToken = default)
    {
        ArgumentOutOfRangeException.ThrowIfNegative(spent);

        Skill? stamina = await _database.Skills
            .SingleOrDefaultAsync(s => s.Key == StaminaPool.SkillKey, cancellationToken);

        await using var transaction = await _database.Database.BeginTransactionAsync(cancellationToken);

        List<Character> locked = await _database.Characters
            .FromSqlInterpolated($"SELECT * FROM characters WHERE id = {characterId} FOR UPDATE")
            .ToListAsync(cancellationToken);

        if (locked.Count != 1)
        {
            return null;
        }

        // Read under the character's lock, which the first sending of this report held until it committed.
        if (reportId is Guid id
            && await AppliedAnswerAsync<StaminaSpentResult>(id, StaminaReportKind, cancellationToken) is { } first)
        {
            return first;
        }

        long xp = stamina?.XpPerHundredStaminaSpent is int rate ? StaminaPool.XpForSpent(spent, rate) : 0;
        long total = 0;

        if (stamina is not null)
        {
            await SkillAwards.AwardAsync(_database, characterId, stamina.Id, xp, cancellationToken);

            total = (await _database.CharacterSkills.FindAsync([characterId, stamina.Id], cancellationToken))?.Xp ?? 0;
        }

        int level = SkillCurve.LevelForXp(total);
        var result = new StaminaSpentResult(xp, level, StaminaPool.Max(level));

        if (reportId is Guid applied)
        {
            RecordApplied(applied, StaminaReportKind, result, DateTimeOffset.UtcNow);
        }

        await _database.SaveChangesAsync(cancellationToken);
        await transaction.CommitAsync(cancellationToken);

        return result;
    }

    private const string StaminaReportKind = "stamina";

    private const string FightReportKind = "fight";

    /// <summary>The answer a report with this id was given, if it was applied; null if it was not.</summary>
    /// <exception cref="InvalidOperationException">If the id was applied as a report of another kind.</exception>
    private async Task<T?> AppliedAnswerAsync<T>(Guid id, string kind, CancellationToken cancellationToken)
        where T : class
    {
        AppliedReport? applied = await _database.AppliedReports
            .AsNoTracking()
            .SingleOrDefaultAsync(r => r.Id == id, cancellationToken);

        if (applied is null)
        {
            return null;
        }

        if (applied.Kind != kind)
        {
            throw new InvalidOperationException($"Report {id} was applied as a {applied.Kind} report, not a {kind} one.");
        }

        return JsonSerializer.Deserialize<T>(applied.Answer)
            ?? throw new InvalidOperationException($"Report {id}'s stored answer does not read.");
    }

    /// <summary>Records a report as applied, with its answer, in the save about to be made.</summary>
    private void RecordApplied<T>(Guid id, string kind, T answer, DateTimeOffset at) =>
        _database.AppliedReports.Add(new AppliedReport
        {
            Id = id,
            Kind = kind,
            AppliedAt = at,
            Answer = JsonSerializer.Serialize(answer),
        });

    /// <summary>A character's stamina level, which sizes their pool (ADR-0017).</summary>
    private async Task<int> StaminaLevelAsync(int characterId, CancellationToken cancellationToken)
    {
        long xp = await _database.CharacterSkills
            .Where(s => s.CharacterId == characterId && s.Skill!.Key == StaminaPool.SkillKey)
            .Select(s => s.Xp)
            .SingleOrDefaultAsync(cancellationToken);

        return SkillCurve.LevelForXp(xp);
    }

    /// <summary>Applies one hit, if the rules allow it.</summary>
    /// <remarks>
    /// <para>
    /// <strong>Three round trips holding the lock, not fifteen</strong> (task 198). Hits on a pair queue behind each
    /// other's lock, so whatever a hit does while holding it, every hit behind it waits out too. On a machine whose
    /// cores the game fills, a round trip through Docker into its virtual machine costs about 40 ms, and fifteen of
    /// them held the lock 0.6 s a hit: two players firing outran it, and the queue grew to ten seconds. So what a
    /// hit on either character cannot change is read before the lock, in one round trip (task 202), and after it come
    /// one read of what another hit could have changed, the save and the commit: five in all.
    /// </para>
    /// <para>
    /// <strong>The read cannot share the lock's statement.</strong> A statement sees the database as it was when the
    /// statement began. The rows it locks are fetched again once the lock is granted, but anything it joins to them
    /// is not, so a hit that queued would read the skill rows and attack records from before the hit ahead of it:
    /// it would overwrite that hit's XP, insert a row that hit had already inserted, and judge an answer by an old
    /// attack. Tried, and caught by
    /// <c>A_hit_queued_behind_another_keeps_what_that_hit_wrote</c>, which fails on a duplicate key.
    /// </para>
    /// <para>
    /// <strong>A clock, not a time</strong>, read once the lock is held. A hit that queued is decided after the hits
    /// ahead of it, which recorded their attacks and fights at their own later times; judged by when it arrived, an
    /// answer would find its provocation in the future and be refused, and a fight's clock could be written
    /// backwards.
    /// </para>
    /// </remarks>
    public async Task<HitResult> HitAsync(
        HitRequest request, TimeProvider clock, CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(clock);

        long started = Stopwatch.GetTimestamp();
        using RoundTripTally tally = RoundTripTally.Begin();
        int readsBeforeLock = 0;
        int lockRoundTrips = 0;

        // Every answer says where its time went (task 198). A refusal is stamped before its rollback, which is one
        // more round trip than it counts.
        HitResult Timed(HitResult result) => result with
        {
            Timing = new HitTiming(
                Stopwatch.GetElapsedTime(started), tally.Connecting, readsBeforeLock, lockRoundTrips,
                [.. tally.RoundTrips]),
        };

        if (request.AttackerCharacterId == request.TargetCharacterId)
        {
            return Timed(HitResult.Refused("self"));
        }

        // One connection for the whole hit, rather than one taken from the pool for each read.
        await _database.Database.OpenConnectionAsync(cancellationToken);

        (WeaponLoadout? weapon, Rules? rules, bool targetIsProtected, IReadOnlyList<Skill> skills) =
            await ReadBeforeLockAsync(request.AttackerCharacterId, request.TargetCharacterId, cancellationToken);

        readsBeforeLock = tally.RoundTrips.Count;

        await using var transaction = await _database.Database.BeginTransactionAsync(cancellationToken);

        // The save is one statement and a failure abandons the whole hit, so a savepoint around it protects nothing
        // and costs two more round trips under the lock.
        _database.Database.AutoSavepointsEnabled = false;

        (Character attacker, Character target) = await LockPairAsync(
            request.AttackerCharacterId, request.TargetCharacterId, cancellationToken);

        lockRoundTrips = tally.RoundTrips.Count - readsBeforeLock;

        DateTimeOffset now = clock.GetUtcNow();

        PairState pair = await ReadPairAsync(attacker.Id, target.Id, cancellationToken);

        int? constitutionId = skills.SingleOrDefault(s => s.Key == CombatXp.ConstitutionSkillKey)?.Id;
        int attackerMax = CombatHealth.Max(SkillCurve.LevelForXp(pair.Xp(attacker.Id, constitutionId)));
        int targetMax = CombatHealth.Max(SkillCurve.LevelForXp(pair.Xp(target.Id, constitutionId)));

        int attackerHealth = CombatHealth.Current(attacker.Health, attackerMax, attacker.LastCombatAt, now);
        int targetHealth = CombatHealth.Current(target.Health, targetMax, target.LastCombatAt, now);

        if (attackerHealth <= 0)
        {
            return Timed(HitResult.Refused("attacker_dead"));
        }

        if (targetHealth <= 0)
        {
            return Timed(HitResult.Refused("target_dead"));
        }

        if (weapon is null)
        {
            return Timed(HitResult.Refused("no_weapon"));
        }

        if (rules is null)
        {
            return Timed(HitResult.Refused("no_rules"));
        }

        var attempt = new AttackAttempt
        {
            AttackerFaction = Races.FactionFor(attacker.Race),
            TargetFaction = Races.FactionFor(target.Race),
            Position = request.Position,
            TargetIsProtected = targetIsProtected,
            TargetAttackedAttackerAt = pair.Attack(target.Id, attacker.Id)?.AttackedAt,
            Now = now,
        };

        if (!Pvp.CanAttack(rules.Space, attempt))
        {
            return Timed(HitResult.Refused("not_allowed"));
        }

        RecordAttack(pair, attacker.Id, target.Id, now);

        int damage = Hits.Damage(weapon.Damage, request.Zone, request.Facing);

        // XP for the damage that landed, not for overkill: a 90-point shot on somebody with 10 left is worth 10.
        int dealt = Math.Min(damage, targetHealth);
        int targetAfter = targetHealth - dealt;

        // Health as it stands now, then the clock: see the class remarks.
        attacker.Health = attackerHealth;
        attacker.LastCombatAt = now;
        target.Health = targetAfter;
        target.LastCombatAt = now;

        long weaponXp = AwardCombatXp(skills, attacker.Id, weapon.SkillKey, dealt);

        bool killed = targetAfter == 0;

        if (killed)
        {
            // Only recorded here, in the save already being made; what it costs is taken once the lock is let go
            // (task 103). The system is the one whose rules allowed it.
            DeathCostService.RecordDeath(_database, target, attacker.Id, rules.StarSystemId, now);
        }

        await _database.SaveChangesAsync(cancellationToken);
        await transaction.CommitAsync(cancellationToken);

        return Timed(new HitResult(null, dealt, targetAfter, targetMax, killed, weapon.SkillKey, weaponXp));
    }

    /// <summary>
    /// Applies what a game server's fight did since its last report (ADR-0018 point 3, task 205): the XP for every hit,
    /// the attack records, each fighter's health as the server holds it, and any death, in one transaction. Applied once
    /// by its id: a report sent again is given its first answer.
    /// </summary>
    /// <remarks>
    /// <para>
    /// <strong>The game server decided; this records.</strong> Whether each hit was allowed and what it did was judged
    /// where the fight is, by the rules ported for it (task 204). What lives here is what outlasts the fight: XP is
    /// progression, an attack record licenses an answer after the server is gone, and a death is wealth.
    /// </para>
    /// <para>
    /// <strong>Every character named is locked, lowest id first</strong>, as a hit locks its pair, so a report and a
    /// gathering award, or two reports, cannot interleave on one row or deadlock. The applied id is read under those
    /// locks: a report sent twice at once queues behind the first, which has committed its row by the time the second
    /// reads.
    /// </para>
    /// <para>
    /// <strong>A character that does not exist is left out</strong>, with whatever names them, and said so in the
    /// answer. A report that could never apply would otherwise be retried for ever, holding every later fight back.
    /// </para>
    /// </remarks>
    public async Task<FightReportResult> ReportFightAsync(
        FightReport report, TimeProvider clock, CancellationToken cancellationToken = default)
    {
        ArgumentNullException.ThrowIfNull(report);
        ArgumentNullException.ThrowIfNull(clock);

        int[] named =
        [
            .. report.Hits.SelectMany(h => new[] { h.AttackerCharacterId, h.TargetCharacterId })
                .Concat(report.Fighters.Select(f => f.CharacterId))
                .Concat(report.CreatureKills.SelectMany(k => k.Payees.Select(p => p.CharacterId)))
                .Concat(report.KilledByCreatures.Select(k => k.CharacterId))
                .Distinct()
                .Order(),
        ];

        string[] creatureKeys = [.. report.CreatureKills.Select(k => k.CreatureKey).Distinct()];

        Dictionary<string, int> killXp = await _database.CreatureKinds
            .AsNoTracking()
            .Where(k => creatureKeys.Contains(k.Key))
            .ToDictionaryAsync(k => k.Key, k => k.KillXp, StringComparer.Ordinal, cancellationToken);

        IReadOnlyList<Skill> skills = await _database.Skills.AsNoTracking().OrderBy(s => s.Id).ToListAsync(cancellationToken);
        Rules? rules = await RulesAsync(cancellationToken);

        await using var transaction = await _database.Database.BeginTransactionAsync(cancellationToken);

        List<Character> locked = await _database.Characters
            .FromSqlInterpolated($"SELECT * FROM characters WHERE id = ANY({named}) ORDER BY id FOR UPDATE")
            .ToListAsync(cancellationToken);

        if (await AppliedAnswerAsync<FightReportResult>(report.Id, FightReportKind, cancellationToken) is { } first)
        {
            return first with { Repeat = true };
        }

        Dictionary<int, Character> characters = locked.ToDictionary(c => c.Id);
        int[] present = [.. characters.Keys];

        // Their skill rows, tracked, so XP is added to what is there rather than read again for every hit.
        await _database.CharacterSkills
            .Where(s => present.Contains(s.CharacterId))
            .LoadAsync(cancellationToken);

        int[] attackers = [.. report.Hits.Select(h => h.AttackerCharacterId).Distinct()];

        List<AttackRecord> records = await _database.AttackRecords
            .Where(r => attackers.Contains(r.AttackerCharacterId))
            .ToListAsync(cancellationToken);

        List<int> deaths = [];

        foreach (FightReportHit hit in report.Hits.OrderBy(h => h.At))
        {
            if (!characters.ContainsKey(hit.AttackerCharacterId)
                || !characters.TryGetValue(hit.TargetCharacterId, out Character? target))
            {
                continue;
            }

            AttackRecord? record = records.SingleOrDefault(r =>
                r.AttackerCharacterId == hit.AttackerCharacterId && r.TargetCharacterId == hit.TargetCharacterId);

            if (record is null)
            {
                record = new AttackRecord
                {
                    AttackerCharacterId = hit.AttackerCharacterId,
                    TargetCharacterId = hit.TargetCharacterId,
                    AttackedAt = hit.At,
                };

                records.Add(record);
                _database.AttackRecords.Add(record);
            }
            else if (hit.At > record.AttackedAt)
            {
                record.AttackedAt = hit.At;
            }

            // An unknown weapon skill pays nothing rather than refusing the fight it was part of.
            if (skills.Any(s => s.Key == hit.WeaponSkillKey))
            {
                AwardCombatXp(skills, hit.AttackerCharacterId, hit.WeaponSkillKey, hit.Damage);
            }

            if (hit.Killed)
            {
                // The system whose rules allowed it, as a hit through the API records it; there is one today.
                int system = rules?.StarSystemId
                    ?? await _database.StarSystems.OrderBy(s => s.Id).Select(s => s.Id).FirstAsync(cancellationToken);

                DeathCostService.RecordDeath(_database, target, hit.AttackerCharacterId, system, hit.At);
                deaths.Add(target.Id);
            }
        }

        // Creatures' kills pay everyone who hurt them, once each however often they are named.
        foreach (FightReportCreatureKill kill in report.CreatureKills.OrderBy(k => k.At))
        {
            if (!killXp.TryGetValue(kill.CreatureKey, out int xp))
            {
                continue;
            }

            foreach (FightReportPayee payee in kill.Payees.DistinctBy(p => p.CharacterId))
            {
                if (characters.ContainsKey(payee.CharacterId) && skills.Any(s => s.Key == payee.WeaponSkillKey))
                {
                    AwardWeaponXp(skills, payee.CharacterId, payee.WeaponSkillKey, xp);
                }
            }
        }

        foreach (FightReportKilledByCreature killed in report.KilledByCreatures.OrderBy(k => k.At))
        {
            if (!characters.TryGetValue(killed.CharacterId, out Character? target))
            {
                continue;
            }

            int system = rules?.StarSystemId
                ?? await _database.StarSystems.OrderBy(s => s.Id).Select(s => s.Id).FirstAsync(cancellationToken);

            DeathCostService.RecordDeath(_database, target, null, system, killed.At, killed.CreatureKey);
            deaths.Add(target.Id);
        }

        foreach (FightReportFighter fighter in report.Fighters)
        {
            if (characters.TryGetValue(fighter.CharacterId, out Character? character))
            {
                character.Health = fighter.Health;
                character.LastCombatAt = fighter.LastCombatAt;
            }
        }

        int? constitutionId = skills.SingleOrDefault(s => s.Key == CombatXp.ConstitutionSkillKey)?.Id;

        var result = new FightReportResult(
            false,
            [
                .. present.Select(id => new FighterAfterReport(
                    id,
                    CombatHealth.Max(SkillCurve.LevelForXp(_database.CharacterSkills.Local
                        .SingleOrDefault(s => s.CharacterId == id && s.SkillId == constitutionId)?.Xp ?? 0)))),
            ],
            deaths,
            [.. named.Except(present)])
        {
            UnknownCreatures = [.. creatureKeys.Except(killXp.Keys).Order(StringComparer.Ordinal)],
        };

        RecordApplied(report.Id, FightReportKind, result, clock.GetUtcNow());

        await _database.SaveChangesAsync(cancellationToken);
        await transaction.CommitAsync(cancellationToken);

        return result;
    }

    /// <summary>
    /// Brings a dead character back at the station they last docked at, with full health (ADR-0016).
    /// </summary>
    /// <remarks>
    /// A character who never docked anywhere comes back at the first station on their home world, which is
    /// where they started. What dying costs (ADR-0016's materials and wear) is task 103, not this.
    /// </remarks>
    /// <exception cref="RespawnException">If they are not dead, or there is nowhere to put them.</exception>
    public async Task<RespawnResult> RespawnAsync(
        int characterId, DateTimeOffset now, CancellationToken cancellationToken = default)
    {
        Character character = await _database.Characters
            .SingleOrDefaultAsync(c => c.Id == characterId, cancellationToken)
            ?? throw new RespawnException($"No character {characterId}.", "no_character");

        int max = await MaxHealthAsync(characterId, cancellationToken);

        if (CombatHealth.Current(character.Health, max, character.LastCombatAt, now) > 0)
        {
            throw new RespawnException("Only the dead respawn.", "not_dead");
        }

        Station station = await _database.Stations
            .Where(s => s.Id == character.LastDockedStationId)
            .SingleOrDefaultAsync(cancellationToken)
            ?? await _database.Stations
                .Where(s => s.BodyId == character.HomeBodyId && s.RetiredAt == null)
                .OrderBy(s => s.Id)
                .FirstOrDefaultAsync(cancellationToken)
            ?? throw new RespawnException("There is no station to come back at.", "no_station");

        // Full health, and no fight to wait out.
        character.Health = null;
        character.LastCombatAt = null;

        await _database.SaveChangesAsync(cancellationToken);

        return new RespawnResult(station.Id, station.Key, max, max);
    }

    /// <summary>The most health a character has: their constitution level's (ADR-0017).</summary>
    public async Task<int> MaxHealthAsync(int characterId, CancellationToken cancellationToken = default)
    {
        long xp = await _database.CharacterSkills
            .Where(s => s.CharacterId == characterId && s.Skill!.Key == CombatXp.ConstitutionSkillKey)
            .Select(s => s.Xp)
            .SingleOrDefaultAsync(cancellationToken);

        return CombatHealth.Max(SkillCurve.LevelForXp(xp));
    }

    /// <summary>The weapon in Weapon 1, if it is a weapon and not broken.</summary>
    /// <remarks>
    /// Weapon 1 only, for now: switching between the two weapons is a client action that does not exist yet,
    /// and until it does the first slot is the one held.
    /// </remarks>
    public async Task<WeaponLoadout?> LoadoutAsync(int characterId, CancellationToken cancellationToken = default) =>
        await HeldWeapon(characterId).SingleOrDefaultAsync(cancellationToken);

    /// <summary>
    /// Whether a character is still under new-player protection: the main story not yet finished (ADR-0008).
    /// </summary>
    /// <remarks>One round trip: any live main-story quest they have not completed.</remarks>
    public async Task<bool> IsProtectedAsync(int characterId, CancellationToken cancellationToken = default) =>
        await UnfinishedMainStory(characterId).AnyAsync(cancellationToken);

    /// <summary>The system's faction space, as seeded from content (task 104), or null if none is.</summary>
    public async Task<FactionSpace?> FactionSpaceAsync(CancellationToken cancellationToken = default) =>
        (await RulesAsync(cancellationToken))?.Space;

    /// <summary>The faction space and the system it belongs to, in one round trip.</summary>
    private async Task<Rules?> RulesAsync(CancellationToken cancellationToken) =>
        ToRules(await RulesRows().FirstOrDefaultAsync(cancellationToken));

    /// <summary>
    /// What a hit on either character cannot change -- the weapon, the rules, protection and the skills -- in one
    /// round trip, where it was four (task 202).
    /// </summary>
    /// <remarks>
    /// <para>
    /// Each part is the query its own method sends (<see cref="LoadoutAsync"/>, <see cref="RulesAsync"/>,
    /// <see cref="IsProtectedAsync"/>) composed into one statement, so a hit and a status cannot come to judge a weapon
    /// or protection differently. It hangs off the attacker's row only to have a row to hang from.
    /// </para>
    /// <para>
    /// <strong>Untracked, and never a character.</strong> A tracked entity is not refreshed by a later query that
    /// returns it, so a character read here would hide what the lock reads, and a hit that queued would be judged on
    /// health from before the hit ahead of it.
    /// </para>
    /// </remarks>
    private async Task<BeforeLock> ReadBeforeLockAsync(
        int attackerId, int targetId, CancellationToken cancellationToken)
    {
        IQueryable<WeaponLoadout> weapon = HeldWeapon(attackerId);
        IQueryable<RulesRow> rules = RulesRows();
        IQueryable<QuestDef> unfinished = UnfinishedMainStory(targetId);

        var read = await _database.Characters
            .AsNoTracking()
            .AsSingleQuery()
            .Where(c => c.Id == attackerId)
            .Select(c => new
            {
                Weapon = weapon.FirstOrDefault(),
                Rules = rules.FirstOrDefault(),
                TargetIsProtected = unfinished.Any(),
                Skills = _database.Skills.OrderBy(s => s.Id).ToList(),
            })
            .SingleOrDefaultAsync(cancellationToken);

        // No attacker: the lock will say so.
        return read is null
            ? new BeforeLock(null, null, false, [])
            : new BeforeLock(read.Weapon, ToRules(read.Rules), read.TargetIsProtected, read.Skills);
    }

    /// <summary>What is in a character's Weapon 1, if it is a weapon and not broken: at most one.</summary>
    private IQueryable<WeaponLoadout> HeldWeapon(int characterId) =>
        _database.ItemInstances
            .Where(i => i.Inventory!.CharacterId == characterId
                && i.Inventory.Kind == InventoryKind.Equipped
                && i.EquippedSlot == EquipmentSlot.Weapon1
                && i.DestroyedAt == null
                && i.Condition > 0
                && i.ItemDef!.WeaponSkillId != null)
            .OrderBy(i => i.Id)
            .Select(i => new WeaponLoadout(
                i.Id,
                i.ItemDef!.Key,
                i.ItemDef.Name,
                i.ItemDef.WeaponSkill!.Key,
                i.ItemDef.WeaponDamage!.Value,
                i.ItemDef.WeaponCooldownMs!.Value,
                i.ItemDef.WeaponRangeMetres!.Value,
                i.ItemDef.WeaponHeatPerShot == null
                    ? null
                    : new WeaponHeatContent(
                        i.ItemDef.WeaponHeatPerShot.Value,
                        i.ItemDef.WeaponHeatDrainPerSecond!.Value,
                        i.ItemDef.WeaponHeatDrainDelayMs!.Value,
                        i.ItemDef.WeaponOverheatMs!.Value,
                        i.ItemDef.WeaponHeatRestartAt!.Value),
                i.ItemDef.WeaponHeavyChargeMs == null
                    ? null
                    : new WeaponHeavyContent(
                        i.ItemDef.WeaponHeavyChargeMs.Value,
                        i.ItemDef.WeaponHeavyDamagePercent!.Value,
                        i.ItemDef.WeaponHeavyHeat!.Value,
                        i.ItemDef.WeaponHeavyPierces!.Value)));

    /// <summary>Every live main-story quest a character has not completed: protected while there is one.</summary>
    private IQueryable<QuestDef> UnfinishedMainStory(int characterId) =>
        _database.QuestDefs
            .Where(q => q.Kind == QuestKind.MainStory && q.RetiredAt == null)
            .Where(q => !_database.CharacterQuests.Any(c =>
                c.CharacterId == characterId && c.QuestDefId == q.Id && c.State == QuestState.Completed));

    /// <summary>The first system with faction space, and its capital: what <see cref="ToRules"/> needs.</summary>
    private IQueryable<RulesRow> RulesRows() =>
        from system in _database.StarSystems
        join capital in _database.Bodies on system.FactionCapitalBodyId equals (int?)capital.Id
        orderby system.Id
        select new RulesRow(
            system.Id,
            capital.Key,
            capital.SystemX,
            capital.SystemY,
            capital.SystemZ,
            system.FactionSafeRadiusKm,
            system.FactionContestedRadiusKm,
            system.FactionADirectionX,
            system.FactionADirectionY,
            system.FactionADirectionZ,
            system.FactionRetaliationSeconds);

    private static Rules? ToRules(RulesRow? row)
    {
        if (row?.CapitalX is not double x || row.CapitalY is not double y || row.CapitalZ is not double z)
        {
            return null;
        }

        var content = new Domain.Content.FactionSpaceContent(
            row.CapitalKey,
            row.SafeRadiusKm!.Value,
            row.ContestedRadiusKm!.Value,
            [row.DirectionX!.Value, row.DirectionY!.Value, row.DirectionZ!.Value],
            row.RetaliationSeconds!.Value);

        return new Rules(FactionSpace.FromContent(content, new SystemPosition(x, y, z)), row.StarSystemId);
    }

    /// <summary>
    /// The weapon's XP, shared with its siblings (ADR-0015), and constitution's third on top (ADR-0017).
    /// </summary>
    /// <remarks>
    /// Into the attacker's skill rows <see cref="ReadPairAsync"/> already holds, so awarding is never a round trip
    /// under the lock (<see cref="SkillAwards.AwardTracked"/>).
    /// </remarks>
    /// <returns>What the weapon used kept, for the report.</returns>
    private long AwardCombatXp(IReadOnlyList<Skill> skills, int characterId, string weaponSkillKey, int damage)
    {
        Skill used = skills.Single(s => s.Key == weaponSkillKey);

        if (used.XpPerHundredDamage is not int rate)
        {
            return 0;
        }

        return AwardWeaponXp(skills, characterId, weaponSkillKey, CombatXp.ForDamage(damage, rate));
    }

    /// <summary>
    /// Weapon XP, however it was earned -- a hit's damage, a creature's kill (task 218) -- shared with the weapon's
    /// siblings (ADR-0015), and constitution's third on top (ADR-0017).
    /// </summary>
    /// <returns>What the weapon used kept.</returns>
    private long AwardWeaponXp(IReadOnlyList<Skill> skills, int characterId, string weaponSkillKey, long xp)
    {
        Skill used = skills.Single(s => s.Key == weaponSkillKey);

        if (used.AsWeapon() is not { } usedWeapon)
        {
            return 0;
        }

        IReadOnlyDictionary<string, long> shares = WeaponXp.Share(
            usedWeapon, xp, skills.Select(s => s.AsWeapon()).OfType<WeaponSkill>());

        foreach ((string key, long share) in shares)
        {
            SkillAwards.AwardTracked(_database, characterId, skills.Single(s => s.Key == key).Id, share);
        }

        if (skills.SingleOrDefault(s => s.Key == CombatXp.ConstitutionSkillKey) is { } constitution)
        {
            SkillAwards.AwardTracked(_database, characterId, constitution.Id, CombatXp.ConstitutionShare(xp));
        }

        return shares.GetValueOrDefault(weaponSkillKey);
    }

    private void RecordAttack(PairState pair, int attackerId, int targetId, DateTimeOffset now)
    {
        if (pair.Attack(attackerId, targetId) is { } record)
        {
            record.AttackedAt = now;

            return;
        }

        _database.AttackRecords.Add(new AttackRecord
        {
            AttackerCharacterId = attackerId,
            TargetCharacterId = targetId,
            AttackedAt = now,
        });
    }

    /// <summary>Both characters, locked, as they stand once the lock is granted.</summary>
    /// <remarks>Lower id first, so two players shooting each other at the same moment cannot deadlock.</remarks>
    private async Task<(Character Attacker, Character Target)> LockPairAsync(
        int attackerId, int targetId, CancellationToken cancellationToken)
    {
        int first = Math.Min(attackerId, targetId);
        int second = Math.Max(attackerId, targetId);

        List<Character> locked = await _database.Characters
            .FromSqlInterpolated(
                $"SELECT * FROM characters WHERE id IN ({first}, {second}) ORDER BY id FOR UPDATE")
            .ToListAsync(cancellationToken);

        Character attacker = locked.SingleOrDefault(c => c.Id == attackerId)
            ?? throw new InvalidOperationException($"Character {attackerId} does not exist.");
        Character target = locked.SingleOrDefault(c => c.Id == targetId)
            ?? throw new InvalidOperationException($"Character {targetId} does not exist.");

        return (attacker, target);
    }

    /// <summary>
    /// Everything about the pair another hit could have changed: their skill rows and the attacks between them, in
    /// one round trip, read once the lock is held so it sees what the hit ahead of this one wrote.
    /// </summary>
    /// <remarks>
    /// A single query on purpose: split, it would be a round trip for each collection, under the lock.
    /// </remarks>
    private async Task<PairState> ReadPairAsync(int attackerId, int targetId, CancellationToken cancellationToken)
    {
        int[] pair = [attackerId, targetId];

        var read = await _database.Characters
            .Where(c => pair.Contains(c.Id))
            .AsSingleQuery()
            .Select(c => new
            {
                Skills = _database.CharacterSkills.Where(s => s.CharacterId == c.Id).ToList(),
                Attacks = _database.AttackRecords
                    .Where(r => r.AttackerCharacterId == c.Id && pair.Contains(r.TargetCharacterId))
                    .ToList(),
            })
            .ToListAsync(cancellationToken);

        return new PairState([.. read.SelectMany(r => r.Skills)], [.. read.SelectMany(r => r.Attacks)]);
    }

    /// <summary>The faction space a hit is judged by, and the system it belongs to.</summary>
    private sealed record Rules(FactionSpace Space, int StarSystemId);

    /// <summary>A system's faction space as stored, and where its capital is.</summary>
    private sealed record RulesRow(
        int StarSystemId,
        string CapitalKey,
        double? CapitalX,
        double? CapitalY,
        double? CapitalZ,
        double? SafeRadiusKm,
        double? ContestedRadiusKm,
        double? DirectionX,
        double? DirectionY,
        double? DirectionZ,
        double? RetaliationSeconds);

    /// <summary>What a hit reads before the lock: nothing a hit on either character changes.</summary>
    private sealed record BeforeLock(
        WeaponLoadout? Weapon, Rules? Rules, bool TargetIsProtected, IReadOnlyList<Skill> Skills);

    /// <summary>The pair's skill rows and the attacks between them, as read under the lock.</summary>
    private sealed record PairState(IReadOnlyList<CharacterSkill> Skills, IReadOnlyList<AttackRecord> Attacks)
    {
        public long Xp(int characterId, int? skillId) =>
            Skills.SingleOrDefault(s => s.CharacterId == characterId && s.SkillId == skillId)?.Xp ?? 0;

        public AttackRecord? Attack(int attackerId, int targetId) =>
            Attacks.SingleOrDefault(r => r.AttackerCharacterId == attackerId && r.TargetCharacterId == targetId);
    }
}
