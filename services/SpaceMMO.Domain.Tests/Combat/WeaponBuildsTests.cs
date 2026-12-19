using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Economy;
using SpaceMMO.Domain.Progression;
using Xunit;

namespace SpaceMMO.Domain.Tests.Combat;

/// <summary>What a weapon's points may be spent on, and what may be on the keys (task 231 step 3).</summary>
public sealed class WeaponBuildsTests
{
    /// <summary>Two trees, each an active with two upgrades, eight passives and a capstone: "a.active", "b.p3".</summary>
    private static readonly WeaponNode[] Nodes = [.. new[] { "a", "b" }.SelectMany(Tree)];

    private static readonly string[] TenOfA =
        ["a.active", "a.up1", "a.up2", "a.p1", "a.p2", "a.p3", "a.p4", "a.p5", "a.p6", "a.p7"];

    private static IEnumerable<WeaponNode> Tree(string tree) =>
    [
        new($"{tree}.active", tree, WeaponNodeKind.Active, null),
        new($"{tree}.up1", tree, WeaponNodeKind.Upgrade, $"{tree}.active"),
        new($"{tree}.up2", tree, WeaponNodeKind.Upgrade, $"{tree}.active"),
        .. Enumerable.Range(1, 8).Select(i => new WeaponNode($"{tree}.p{i}", tree, WeaponNodeKind.Passive, null)),
        new($"{tree}.cap", tree, WeaponNodeKind.Capstone, null),
    ];

    private static string? Taking(int level, params string[] keys) =>
        WeaponBuilds.WhyNotTaken(Nodes, keys.ToHashSet(), level);

    [Fact]
    public void Nothing_taken_is_allowed_at_any_level() => Assert.Null(Taking(1));

    [Theory]
    [InlineData(3, "not_enough_points")]
    [InlineData(4, null)]
    public void The_first_point_arrives_at_level_four(int level, string? refusal) =>
        Assert.Equal(refusal, Taking(level, "a.p1"));

    [Theory]
    [InlineData(6, "not_enough_points")]
    [InlineData(7, null)]
    public void Each_node_is_a_point_whichever_tree_it_is_in(int level, string? refusal) =>
        Assert.Equal(refusal, Taking(level, "a.p1", "b.p1"));

    [Fact]
    public void An_upgrade_needs_its_own_active_and_may_come_with_it()
    {
        Assert.Equal("needs_active", Taking(70, "a.up1"));
        Assert.Equal("needs_active", Taking(70, "a.up1", "b.active"));
        Assert.Null(Taking(70, "a.up1", "a.active"));
    }

    [Fact]
    public void A_capstone_needs_ten_others_in_its_own_tree()
    {
        Assert.Equal("needs_points_in_tree", Taking(99, [.. TenOfA[..9], "a.cap"]));
        Assert.Equal("needs_points_in_tree", Taking(99, [.. TenOfA[..9], "b.p1", "a.cap"]));
        Assert.Equal("needs_points_in_tree", Taking(99, [.. TenOfA, "b.cap"]));
        Assert.Null(Taking(99, [.. TenOfA, "a.cap"]));
    }

    [Fact]
    public void A_node_no_tree_has_is_refused() => Assert.Equal("unknown_node", Taking(99, "a.p1", "c.p1"));

    [Theory]
    [InlineData("a.active", null, "b.active", null)]
    [InlineData(null, null, null, null)]
    [InlineData("a.active", "a.active", null, "equipped_twice")]
    [InlineData("a.p1", null, null, "not_an_ability")]
    [InlineData("a.up1", null, null, "not_taken")]
    public void Only_actives_taken_go_on_the_keys_and_once_each(string? q, string? r, string? f, string? refusal)
    {
        HashSet<string> taken = ["a.active", "b.active", "a.p1"];

        Assert.Equal(refusal, WeaponBuilds.WhyNotEquipped(Nodes, taken, [q, r, f]));
    }

    [Fact]
    public void There_are_three_keys() =>
        Assert.Equal("wrong_slots", WeaponBuilds.WhyNotEquipped(Nodes, new HashSet<string> { "a.active" }, ["a.active"]));

    [Theory]
    [InlineData(1, 0)]
    [InlineData(20, 0)]
    [InlineData(21, 100)]
    [InlineData(70, 5_000)]
    public void A_reset_is_free_through_twenty_then_rises_with_the_level(int level, long credits) =>
        Assert.Equal(Credits.FromWholeCredits(credits), WeaponBuilds.ResetPrice(level));

    // ── The content that gives them ──────────────────────────────────────────

    private static WeaponNodeContent AsContent(WeaponNode n) => new(
        n.Key, n.Key, n.Kind, "Does something.", n.Upgrades, n.Kind == WeaponNodeKind.Active ? 12 : null);

    private static WeaponTreesContent Trees(Func<WeaponNodeContent, WeaponNodeContent>? change = null) => new(
        "rifle",
        [.. Nodes.GroupBy(n => n.Tree).Select(t => new WeaponTreeContent(
            t.Key, t.Key, "A theme", [.. t.Select(AsContent).Select(change ?? (n => n))]))]);

    private static string[] Problems(params WeaponTreesContent[] trees) =>
    [
        .. ContentValidator.Validate(ContentPack.Empty with
        {
            Skills =
            [
                new SkillContent(
                    "rifle", "Rifle", SkillCategory.Combat,
                    new WeaponSkillContent(WeaponFamily.Laser, WeaponType.Ranged, WeaponMount.OnFoot, 12)),
                new SkillContent("mining", "Mining", SkillCategory.Life),
                new SkillContent("constitution", "Constitution", SkillCategory.Combat),
            ],
            WeaponTrees = trees,
        }).Where(e => e.Scope.StartsWith("weapon tree", StringComparison.Ordinal)).Select(e => e.Message),
    ];

    [Fact]
    public void Trees_as_the_design_has_them_are_accepted() => Assert.Empty(Problems(Trees()));

    [Fact]
    public void What_the_design_rules_out_is_named()
    {
        WeaponTreesContent good = Trees();

        Assert.Contains("not a weapon's", Assert.Single(Problems(good with { Skill = "mining" })), StringComparison.Ordinal);
        Assert.Contains("two different trees", Problems(good with { Trees = [good.Trees[0]] })[0], StringComparison.Ordinal);
        Assert.NotEmpty(Problems(good, good));
        Assert.Contains("a theme", Assert.Single(Problems(good with { Trees = [good.Trees[0] with { Theme = "" }, good.Trees[1]] })), StringComparison.Ordinal);

        // An upgrade on the other tree's active, and a passive that claims to be on one.
        Assert.Contains("a.up1", Assert.Single(Problems(Trees(n => n.Key == "a.up1" ? n with { Upgrades = "b.active" } : n))), StringComparison.Ordinal);
        Assert.Contains("a.p1", Assert.Single(Problems(Trees(n => n.Key == "a.p1" ? n with { Upgrades = "a.active" } : n))), StringComparison.Ordinal);

        Assert.Contains("one capstone", Assert.Single(Problems(Trees(n => n.Key == "b.cap" ? n with { Kind = WeaponNodeKind.Passive } : n))), StringComparison.Ordinal);
        Assert.Contains("what it does", Assert.Single(Problems(Trees(n => n.Key == "b.p2" ? n with { Effect = " " } : n))), StringComparison.Ordinal);

        // Nothing to wait for, and a wait nothing would use.
        Assert.Contains("a cooldown", Assert.Single(Problems(Trees(n => n.Key == "a.active" ? n with { CooldownSeconds = null } : n))), StringComparison.Ordinal);
        Assert.Contains("b.p1", Assert.Single(Problems(Trees(n => n.Key == "b.p1" ? n with { CooldownSeconds = 5 } : n))), StringComparison.Ordinal);
    }
}
