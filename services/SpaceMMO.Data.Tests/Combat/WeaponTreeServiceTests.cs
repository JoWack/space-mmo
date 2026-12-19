using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data.Combat;
using SpaceMMO.Data.Content;
using SpaceMMO.Data.Entities;
using SpaceMMO.Data.Inventories;
using SpaceMMO.Data.Market;
using SpaceMMO.Domain.Characters;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Economy;
using SpaceMMO.Domain.Items;
using SpaceMMO.Domain.Progression;
using Xunit;

namespace SpaceMMO.Data.Tests.Combat;

/// <summary>A character's weapon points and equipped abilities, with the shipped trees (task 231 step 3).</summary>
[Collection(SharedDatabase.Name)]
public sealed class WeaponTreeServiceTests(DatabaseFixture fixture) : IAsyncLifetime
{
    private const string Rifle = "laser_rifle";

    private readonly DatabaseFixture _fixture = fixture;

    private ContentPack _shipped = ContentPack.Empty;
    private int _ayla;
    private int _other;

    public async Task InitializeAsync()
    {
        await _fixture.ResetAsync();

        _shipped = await ContentLoader.ReadAsync(ContentRoot());

        await SeedAsync(_shipped);

        _ayla = await CharacterAsync("Ayla");
        _other = await CharacterAsync("Other");
    }

    public Task DisposeAsync() => Task.CompletedTask;

    [Fact]
    public async Task A_new_character_has_trees_and_no_points()
    {
        WeaponBuild build = await ReadAsync();

        Assert.Equal((1, 0), (build.Level, build.Points));
        Assert.Empty(build.Taken);
        Assert.Equal(new string?[] { null, null, null }, build.Equipped);

        // Every node the pack authors for it, in its order.
        Assert.Equal(_shipped.WeaponTrees.Single(t => t.Skill == Rifle).Nodes().Select(n => n.Key), build.Nodes.Select(n => n.Key));
    }

    [Fact]
    public async Task A_point_is_spent_and_equipped_in_one_go_and_the_game_server_is_told()
    {
        await LevelAsync(7);

        WeaponBuild build = await ApplyAsync(["pinpoint_exposed", "pinpoint"], [null, "pinpoint", null]);

        Assert.Equal("pinpoint pinpoint_exposed", string.Join(' ', build.Taken));
        Assert.Equal(new string?[] { null, "pinpoint", null }, build.Equipped);

        // With the rifle in hand it is on the second key; with nothing in hand there is nothing to use.
        Assert.Equal(new string?[] { null, null, null }, (await StatusAsync(_ayla)).Abilities);
        await HoldRifleAsync(_ayla);
        await HoldRifleAsync(_other);
        Assert.Equal(new string?[] { null, "pinpoint", null }, (await StatusAsync(_ayla)).Abilities);

        // Another character with the same rifle has none of it.
        Assert.Equal(new string?[] { null, null, null }, (await StatusAsync(_other)).Abilities);
    }

    [Fact]
    public async Task Abilities_can_trade_keys_and_come_off_them()
    {
        await LevelAsync(11);
        await ApplyAsync(["pinpoint", "vent", "sweep"], ["pinpoint", "vent", "sweep"]);

        Assert.Equal(new[] { "vent", "pinpoint", null }, (await ApplyAsync([], ["vent", "pinpoint", null])).Equipped);

        // Left alone when nothing is said about them, and no point is spent twice on one node.
        WeaponBuild again = await ApplyAsync(["pinpoint"], null);
        Assert.Equal(new[] { "vent", "pinpoint", null }, again.Equipped);
        Assert.Equal(3, again.Taken.Count);
    }

    [Fact]
    public async Task A_refusal_changes_nothing()
    {
        await LevelAsync(7);

        // Too many points, and an ability nobody took: with each, the part that was allowed is not done either.
        await RefusedAsync("not_enough_points", () => ApplyAsync(["pinpoint", "vent", "sweep"], null));
        await RefusedAsync("not_taken", () => ApplyAsync(["pinpoint"], ["vent", null, null]));
        await RefusedAsync("unknown_node", () => ApplyAsync(["pinpoint", "fireball"], null));

        Assert.Empty((await ReadAsync()).Taken);
    }

    [Fact]
    public async Task Nothing_changes_within_ten_seconds_of_a_fight()
    {
        await LevelAsync(7);
        await ApplyAsync(["pinpoint"], null);

        DateTimeOffset now = DateTimeOffset.UtcNow;
        await ChangeAsync(c => c.LastCombatAt = now);

        await RefusedAsync("in_combat", () => ApplyAsync([], ["pinpoint", null, null], now.AddSeconds(9.9)));
        await RefusedAsync("in_combat", () => ResetAsync(Credits.Zero, now.AddSeconds(9.9)));

        Assert.Equal("pinpoint", (await ApplyAsync([], ["pinpoint", null, null], now.AddSeconds(10))).Equipped[0]);
    }

    [Fact]
    public async Task A_reset_at_a_low_level_is_free_and_gives_everything_back()
    {
        await LevelAsync(20);
        await RefusedAsync("nothing_spent", () => ResetAsync(Credits.Zero));
        await ApplyAsync(["pinpoint", "vent"], ["pinpoint", null, "vent"]);

        WeaponBuild after = await ResetAsync(Credits.Zero);

        Assert.Empty(after.Taken);
        Assert.Equal(new string?[] { null, null, null }, after.Equipped);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();
        Assert.False(await verify.LedgerEntries.AnyAsync());

        // To spend again.
        Assert.Single((await ApplyAsync(["sweep"], null)).Taken);
    }

    [Fact]
    public async Task A_later_reset_is_paid_for_at_the_price_seen()
    {
        await LevelAsync(30);
        await ApplyAsync(["pinpoint"], null);

        Credits price = (await ReadAsync()).ResetPrice;
        Assert.Equal(Credits.FromWholeCredits(1_000), price);

        // Shown as free a level-up ago; then without the money; and then with it.
        await RefusedAsync("price_changed", () => ResetAsync(Credits.Zero));
        await ChangeAsync(c => c.Balance = Credits.FromWholeCredits(999));
        await Assert.ThrowsAsync<InsufficientFundsException>(() => ResetAsync(price));
        Assert.Single((await ReadAsync()).Taken);

        await ChangeAsync(c => c.Balance = Credits.FromWholeCredits(1_250));
        Assert.Empty((await ResetAsync(price)).Taken);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();
        Assert.Equal(Credits.FromWholeCredits(250), (await verify.Characters.SingleAsync(c => c.Id == _ayla)).Balance);

        LedgerEntry entry = await verify.LedgerEntries.SingleAsync();
        Assert.Equal((_ayla, LedgerReason.WeaponReset, -price), (entry.CharacterId, entry.Reason, entry.DeltaCredits));
    }

    [Fact]
    public async Task One_characters_reset_leaves_anothers_points()
    {
        await LevelAsync(7);
        await LevelAsync(7, _other);
        await ApplyAsync(["pinpoint"], null);
        await ApplyAsync(["vent"], null, character: _other);

        await ResetAsync(Credits.Zero);

        Assert.Equal("vent", Assert.Single((await ReadAsync(_other)).Taken));
    }

    [Fact]
    public async Task A_node_taken_out_of_the_content_gives_its_point_back_and_the_rest_stay()
    {
        await LevelAsync(7);
        await ApplyAsync(["pinpoint", "vent"], ["pinpoint", "vent", null]);

        WeaponTreesContent rifle = _shipped.WeaponTrees.Single(t => t.Skill == Rifle);

        await SeedAsync(_shipped with
        {
            WeaponTrees =
            [
                rifle with
                {
                    Trees = [.. rifle.Trees.Select(t => t with { Nodes = [.. t.Nodes.Where(n => n.Key != "vent" && n.Upgrades != "vent")] })],
                },
            ],
        });

        WeaponBuild after = await ReadAsync();
        Assert.Equal("pinpoint", Assert.Single(after.Taken));
        Assert.Equal(new[] { "pinpoint", null, null }, after.Equipped);
        Assert.DoesNotContain(after.Nodes, n => n.Key == "vent" || n.Upgrades == "vent");

        // And seeding the same pack again takes nothing from anyone.
        await SeedAsync(_shipped);
        Assert.Equal("pinpoint", Assert.Single((await ReadAsync()).Taken));
    }

    [Fact]
    public async Task A_skill_without_trees_has_none() => await RefusedAsync("no_tree", async () =>
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        return await new WeaponTreeService(context).ReadAsync(_ayla, "mining");
    });

    // ── Helpers ──────────────────────────────────────────────────────────────

    private async Task<WeaponBuild> ReadAsync(int? character = null)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        return await new WeaponTreeService(context).ReadAsync(character ?? _ayla, Rifle);
    }

    private async Task<WeaponBuild> ApplyAsync(
        string[] take, string?[]? equipped, DateTimeOffset? at = null, int? character = null)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        return await new WeaponTreeService(context, Clock(at)).ApplyAsync(character ?? _ayla, Rifle, take, equipped);
    }

    private async Task<WeaponBuild> ResetAsync(Credits priceSeen, DateTimeOffset? at = null)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        return await new WeaponTreeService(context, Clock(at)).ResetAsync(_ayla, Rifle, priceSeen);
    }

    private static async Task RefusedAsync(string reason, Func<Task<WeaponBuild>> act) =>
        Assert.Equal(reason, (await Assert.ThrowsAsync<WeaponTreeRefusedException>(act)).Reason);

    private async Task<CombatStatus> StatusAsync(int character)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        return (await new CombatService(context).StatusAsync(character, DateTimeOffset.UtcNow))!;
    }

    private async Task SeedAsync(ContentPack pack)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();
        await new ContentLoader(context).ApplyAsync(pack);
    }

    private async Task LevelAsync(int level, int? character = null)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        context.CharacterSkills.Add(new CharacterSkill
        {
            CharacterId = character ?? _ayla,
            SkillId = await context.Skills.Where(s => s.Key == Rifle).Select(s => s.Id).SingleAsync(),
            Xp = SkillCurve.XpForLevel(level),
        });

        await context.SaveChangesAsync();
    }

    private async Task ChangeAsync(Action<Character> change)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();
        change(await context.Characters.SingleAsync(c => c.Id == _ayla));
        await context.SaveChangesAsync();
    }

    private async Task HoldRifleAsync(int character)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        Inventory pockets = await new InventoryService(context).GetOrCreateCarriedAsync(character);

        var instance = new ItemInstance
        {
            ItemDefId = await context.ItemDefs.Where(i => i.Key == Rifle).Select(i => i.Id).SingleAsync(),
            InventoryId = pockets.Id,
            Condition = 100,
            AcquisitionValue = Credits.FromWholeCredits(100),
            CreatedAt = DateTimeOffset.UtcNow,
        };

        context.ItemInstances.Add(instance);
        await context.SaveChangesAsync();
        await new EquipmentService(context).EquipAsync(character, instance.Id, EquipmentSlot.Weapon1);
    }

    private async Task<int> CharacterAsync(string name)
    {
        await using SpaceMmoDbContext context = _fixture.CreateContext();

        var character = new Character
        {
            Account = new Account { Email = $"{name}@example.com", PasswordHash = "x", CreatedAt = DateTimeOffset.UtcNow },
            Name = name,
            Race = Race.Humanoid,
            HomeBodyId = await context.Bodies.Select(b => b.Id).FirstAsync(),
            CreatedAt = DateTimeOffset.UtcNow,
        };

        context.Characters.Add(character);
        await context.SaveChangesAsync();

        return character.Id;
    }

    private static StoppedClock? Clock(DateTimeOffset? at) => at is { } now ? new StoppedClock(now) : null;

    private sealed class StoppedClock(DateTimeOffset now) : TimeProvider
    {
        public override DateTimeOffset GetUtcNow() => now;
    }

    private static string ContentRoot()
    {
        DirectoryInfo? directory = new(AppContext.BaseDirectory);

        while (directory is not null && !Directory.Exists(Path.Combine(directory.FullName, "data", "weapons")))
        {
            directory = directory.Parent;
        }

        return Path.Combine(directory?.FullName ?? throw new DirectoryNotFoundException("No data/weapons above the tests."), "data");
    }
}
