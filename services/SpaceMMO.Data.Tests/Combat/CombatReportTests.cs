using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data.Combat;
using SpaceMMO.Data.Entities;
using SpaceMMO.Domain.Characters;
using Xunit;

namespace SpaceMMO.Data.Tests.Combat;

/// <summary>
/// Reports from a game server that decides its own fights (ADR-0018, tasks 203 and 205), against a database: the same
/// characters, rifles and faction space as the hits through the API, so a report and a hit can be compared number for
/// number.
/// </summary>
public sealed partial class CombatServiceTests
{
    private async Task<FightReportResult> ReportAsync(FightReport report, DateTimeOffset? when = null)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        return await Service(context).ReportFightAsync(report, new Clock(when ?? T0));
    }

    private static FightReport Report(Guid id, params FightReportHit[] hits) =>
        new(id, hits, []);

    // ── What a report applies ────────────────────────────────────────────────

    [Fact]
    public async Task A_reported_hit_pays_what_the_same_hit_through_the_API_pays()
    {
        // The hit A_local_firing_on_an_intruder_lands... makes: 55 from Orc's rifle on Ayla.
        FightReportResult result = await ReportAsync(new FightReport(
            Guid.NewGuid(),
            [new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0)],
            [new FightReportFighter(_orc, 1_000, T0), new FightReportFighter(_ayla, 945, T0)]));

        Assert.False(result.Repeat);
        Assert.Empty(result.Deaths);
        Assert.Empty(result.Unknown);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(6, await XpAsync(verify, _orc, "laser_rifle"));
        Assert.Equal(1, await XpAsync(verify, _orc, "laser_pistol"));
        Assert.Equal(2, await XpAsync(verify, _orc, "constitution"));

        AttackRecord record = await verify.AttackRecords.SingleAsync();
        Assert.Equal((_orc, _ayla, T0), (record.AttackerCharacterId, record.TargetCharacterId, record.AttackedAt));

        Character ayla = await verify.Characters.SingleAsync(c => c.Id == _ayla);
        Assert.Equal((945, T0), (ayla.Health, ayla.LastCombatAt));
    }

    [Fact]
    public async Task Every_hit_in_a_report_pays_its_own_XP()
    {
        // Two hits of 55, each 7 XP as a hit through the API would be, not one of 110 at 13.
        await ReportAsync(Report(
            Guid.NewGuid(),
            new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0),
            new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0.AddSeconds(1))));

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(12, await XpAsync(verify, _orc, "laser_rifle"));
        Assert.Equal(T0.AddSeconds(1), (await verify.AttackRecords.SingleAsync()).AttackedAt);
    }

    [Fact]
    public async Task An_attack_record_only_moves_forward()
    {
        await ReportAsync(Report(Guid.NewGuid(), new FightReportHit(_orc, _ayla, "laser_rifle", 10, false, T0.AddSeconds(30))));
        await ReportAsync(Report(Guid.NewGuid(), new FightReportHit(_orc, _ayla, "laser_rifle", 10, false, T0)));

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(T0.AddSeconds(30), (await verify.AttackRecords.SingleAsync()).AttackedAt);
    }

    [Fact]
    public async Task A_killing_hit_records_the_death_and_its_killer()
    {
        FightReportResult result = await ReportAsync(new FightReport(
            Guid.NewGuid(),
            [new FightReportHit(_orc, _ayla, "laser_rifle", 40, true, T0)],
            [new FightReportFighter(_ayla, 0, T0)]));

        Assert.Equal(new[] { _ayla }, result.Deaths);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        DeathRecord death = await verify.DeathRecords.SingleAsync();
        Assert.Equal((_ayla, (int?)_orc, T0), (death.CharacterId, death.KillerCharacterId, death.OccurredAt));
        Assert.Null(death.CostsAppliedAt);

        // Dead to the API too, so a respawn is allowed.
        await using SpaceMmoDbContext context = _fixture.CreateContext();
        Assert.Equal(_aStationId, (await Service(context).RespawnAsync(_ayla, T0.AddSeconds(1))).StationId);
    }

    [Fact]
    public async Task The_answer_carries_the_maximum_a_constitution_level_gives()
    {
        // Just short of level 50, which raises the maximum to 1,500; one hit's third reaches it.
        await using (SpaceMmoDbContext context = _fixture.CreateContext())
        {
            int constitution = await context.Skills.Where(s => s.Key == "constitution").Select(s => s.Id).SingleAsync();

            context.CharacterSkills.Add(new CharacterSkill
            {
                CharacterId = _orc, SkillId = constitution, Xp = Domain.Progression.SkillCurve.XpForLevel(50) - 1,
            });

            await context.SaveChangesAsync();
        }

        FightReportResult result = await ReportAsync(Report(
            Guid.NewGuid(), new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0)));

        Assert.Equal(1_500, result.Fighters.Single(f => f.CharacterId == _orc).MaxHealth);
        Assert.Equal(1_000, result.Fighters.Single(f => f.CharacterId == _ayla).MaxHealth);
    }

    [Fact]
    public async Task A_character_that_does_not_exist_is_left_out_and_named()
    {
        FightReportResult result = await ReportAsync(new FightReport(
            Guid.NewGuid(),
            [
                new FightReportHit(_orc, 999_999, "laser_rifle", 55, false, T0),
                new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0),
            ],
            [new FightReportFighter(999_999, 0, T0)]));

        Assert.Equal(999_999, Assert.Single(result.Unknown));

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        // The rest of it applied.
        Assert.Equal(6, await XpAsync(verify, _orc, "laser_rifle"));
    }

    // ── Applied once (ADR-0018 point 5) ──────────────────────────────────────

    [Fact]
    public async Task A_report_sent_again_is_given_its_first_answer_and_applies_nothing()
    {
        var report = new FightReport(
            Guid.NewGuid(),
            [new FightReportHit(_orc, _ayla, "laser_rifle", 55, true, T0)],
            [new FightReportFighter(_ayla, 0, T0)]);

        FightReportResult first = await ReportAsync(report);
        FightReportResult again = await ReportAsync(report, T0.AddSeconds(5));

        Assert.False(first.Repeat);
        Assert.True(again.Repeat);
        Assert.Equal(first.Deaths, again.Deaths);
        Assert.Equal(first.Fighters, again.Fighters);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(6, await XpAsync(verify, _orc, "laser_rifle"));
        Assert.Equal(1, await verify.DeathRecords.CountAsync());
        Assert.Equal(1, await verify.AppliedReports.CountAsync());
    }

    [Fact]
    public async Task A_report_sent_twice_at_once_is_applied_once()
    {
        var report = Report(Guid.NewGuid(), new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0));

        FightReportResult[] both = await Task.WhenAll(ReportAsync(report), ReportAsync(report));

        Assert.Equal(1, both.Count(r => r.Repeat));

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(6, await XpAsync(verify, _orc, "laser_rifle"));
    }

    [Fact]
    public async Task A_stamina_report_sent_again_is_awarded_once()
    {
        Guid id = Guid.NewGuid();

        await using (SpaceMmoDbContext context = _fixture.CreateContext())
        {
            await Service(context).SpendStaminaAsync(_ayla, 500, id);
        }

        long once = await StaminaXpAsync(_ayla);

        await using (SpaceMmoDbContext context = _fixture.CreateContext())
        {
            StaminaSpentResult again = (await Service(context).SpendStaminaAsync(_ayla, 500, id))!;

            Assert.Equal(once, again.XpAwarded);
        }

        Assert.True(once > 0);
        Assert.Equal(once, await StaminaXpAsync(_ayla));

        // And one with no id is applied every time, as before.
        await SpendAsync(_ayla, 500);
        await SpendAsync(_ayla, 500);

        Assert.Equal(3 * once, await StaminaXpAsync(_ayla));
    }

    [Fact]
    public async Task An_id_applied_as_one_kind_of_report_is_not_taken_for_another()
    {
        Guid id = Guid.NewGuid();

        await ReportAsync(Report(id, new FightReportHit(_orc, _ayla, "laser_rifle", 55, false, T0)));

        await using SpaceMmoDbContext context = _fixture.CreateContext();

        await Assert.ThrowsAsync<InvalidOperationException>(() => Service(context).SpendStaminaAsync(_ayla, 100, id));
    }

    // ── What a game server joining is told ───────────────────────────────────

    [Fact]
    public async Task Status_carries_faction_protection_and_the_attacks_still_in_the_window()
    {
        // Orc on Ayla now, Ayla on Orc six minutes ago: the window is five.
        await ReportAsync(Report(Guid.NewGuid(), new FightReportHit(_ayla, _orc, "laser_rifle", 10, false, T0.AddMinutes(-6))));
        await ReportAsync(Report(Guid.NewGuid(), new FightReportHit(_orc, _ayla, "laser_rifle", 10, false, T0)));

        await using SpaceMmoDbContext context = _fixture.CreateContext();

        CombatStatus ayla = (await Service(context).StatusAsync(_ayla, T0.AddSeconds(1)))!;
        CombatStatus orc = (await Service(context).StatusAsync(_orc, T0.AddSeconds(1)))!;
        CombatStatus newbie = (await Service(context).StatusAsync(_newbie, T0))!;

        Assert.Equal(Faction.A, ayla.Faction);
        Assert.Equal(Faction.B, orc.Faction);
        Assert.False(ayla.IsProtected);
        Assert.True(newbie.IsProtected);

        Assert.Equal(new[] { new RecentAttack(_orc, _ayla, T0) }, ayla.RecentAttacks);
        Assert.Equal(new[] { new RecentAttack(_orc, _ayla, T0) }, orc.RecentAttacks);
    }

    // ── Creatures (task 218) ─────────────────────────────────────────────────

    private const string Predator = "creature_rooftop_predator";

    /// <summary>The Predator as content authors it: 110 XP a kill.</summary>
    private async Task SeedPredatorAsync()
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        context.CreatureKinds.Add(new CreatureKind
        {
            Key = Predator,
            Name = "Rooftop Predator",
            Asset = "RooftopPredator",
            Temper = SpaceMMO.Domain.Creatures.CreatureTemper.Hostile,
            Health = 900,
            WalkMetresPerSecond = 0.8,
            RunMetresPerSecond = 8.0,
            NoticeMetres = 20.0,
            ChaseMetres = 60.0,
            RespawnSeconds = 300,
            KillXp = 110,
            AttackClip = "Rake",
            AttackDamage = 50,
            AttackEverySeconds = 1.4,
        });

        await context.SaveChangesAsync();
    }

    private static FightReport CreatureReport(Guid id, params FightReportCreatureKill[] kills) =>
        new(id, [], []) { CreatureKills = kills };

    [Fact]
    public async Task A_creatures_kill_pays_everyone_who_hurt_it_its_kill_xp_once_each()
    {
        await SeedPredatorAsync();

        // Orc named twice -- he hurt it with two shots -- and paid once.
        FightReportResult result = await ReportAsync(CreatureReport(
            Guid.NewGuid(),
            new FightReportCreatureKill(Predator, T0,
            [
                new FightReportPayee(_orc, "laser_rifle"),
                new FightReportPayee(_ayla, "laser_rifle"),
                new FightReportPayee(_orc, "laser_rifle"),
            ])));

        Assert.Empty(result.Deaths);
        Assert.Empty(result.UnknownCreatures);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        // 110 shared as a hit's XP is: 80% to the rifle and the rest to its sibling, a third again to constitution.
        foreach (int who in new[] { _orc, _ayla })
        {
            Assert.Equal(88, await XpAsync(verify, who, "laser_rifle"));
            Assert.Equal(22, await XpAsync(verify, who, "laser_pistol"));
            Assert.Equal(36, await XpAsync(verify, who, "constitution"));
        }

        // A creature is nobody's to have attacked: no record licenses an answer.
        Assert.Empty(await verify.AttackRecords.ToListAsync());
    }

    [Fact]
    public async Task A_creatures_kill_sent_twice_pays_once()
    {
        await SeedPredatorAsync();

        FightReport report = CreatureReport(
            Guid.NewGuid(), new FightReportCreatureKill(Predator, T0, [new FightReportPayee(_orc, "laser_rifle")]));

        await ReportAsync(report);
        FightReportResult again = await ReportAsync(report);

        Assert.True(again.Repeat);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(88, await XpAsync(verify, _orc, "laser_rifle"));
    }

    [Fact]
    public async Task A_kill_of_a_creature_content_does_not_have_pays_nothing_and_says_so()
    {
        await SeedPredatorAsync();

        FightReportResult result = await ReportAsync(CreatureReport(
            Guid.NewGuid(),
            new FightReportCreatureKill("creature_nobody", T0, [new FightReportPayee(_orc, "laser_rifle")])));

        Assert.Equal(["creature_nobody"], result.UnknownCreatures);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(0, await XpAsync(verify, _orc, "laser_rifle"));
    }

    [Fact]
    public async Task A_character_a_creature_killed_is_dead_with_the_creature_for_killer()
    {
        await SeedPredatorAsync();

        FightReportResult result = await ReportAsync(new FightReport(
            Guid.NewGuid(), [], [new FightReportFighter(_ayla, 0, T0)])
        {
            KilledByCreatures = [new FightReportKilledByCreature(_ayla, Predator, T0)],
        });

        Assert.Equal([_ayla], result.Deaths);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        DeathRecord death = await verify.DeathRecords.SingleAsync();
        Assert.Equal((_ayla, (int?)null, Predator, T0), (death.CharacterId, death.KillerCharacterId, death.KillerCreatureKey, death.OccurredAt));
        Assert.Null(death.CostsAppliedAt);

        Character ayla = await verify.Characters.SingleAsync(c => c.Id == _ayla);
        Assert.Equal(0, ayla.Health);
    }
}
