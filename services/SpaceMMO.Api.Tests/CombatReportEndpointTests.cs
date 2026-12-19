using System.Net;
using System.Runtime.CompilerServices;
using System.Text;
using System.Text.Json;
using System.Text.Json.Nodes;
using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data;
using SpaceMMO.Data.Entities;
using Xunit;

namespace SpaceMMO.Api.Tests;

/// <summary>
/// The game server's fight over the wire (ADR-0018, tasks 203 and 205): what it reads to judge hits, and the report it
/// sends behind them, each tested against what the other side actually sends.
/// </summary>
/// <remarks>
/// <para>
/// <strong>Both directions are files.</strong> What the API answers for <c>/combat/rules</c> and
/// <c>/combat/{id}</c> is written beside the C++ tests that parse it, as <c>/world/creatures</c> is. What the game
/// server sends is written by the C++ test that builds it (<c>SpaceMMO.Combat.ReportBodyIsWhatTheApiReads</c>), and
/// posted here as it stands. So a field misnamed on either side fails a test rather than a fight.
/// </para>
/// <para>
/// <strong>Character ids and clocks are made stable</strong> before an answer is kept, or the files would change every
/// run: the local is written as 101 and the intruder as 102, and every "seconds ago" as 12.5. The names and shapes, which
/// are what can be wrong, are the API's own. The game server's body uses 101 and 102, and is mapped back here.
/// </para>
/// </remarks>
public sealed partial class CombatEndpointTests
{
    private static readonly string[] CasesFolder = ["client", "Source", "SpaceMMOBackend", "Private", "Tests", "Cases"];

    private const int LocalOnTheWire = 101;

    private const int IntruderOnTheWire = 102;

    // ── What the game server reads ───────────────────────────────────────────

    [Fact]
    public async Task Nobody_but_the_game_server_may_read_the_rules_or_report_a_fight()
    {
        HttpResponseMessage rules = await _client.GetAsync(new Uri("/combat/rules", UriKind.Relative));
        HttpResponseMessage report = await _client.PostAsync(
            new Uri("/combat/reports", UriKind.Relative),
            new StringContent(Report(Guid.NewGuid(), 55, killed: false), Encoding.UTF8, "application/json"));

        Assert.Equal(HttpStatusCode.Unauthorized, rules.StatusCode);
        Assert.Equal(HttpStatusCode.Unauthorized, report.StatusCode);

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.False(await verify.AttackRecords.AnyAsync());
    }

    [Fact]
    public async Task The_rules_are_the_seeded_faction_space_and_the_client_reads_this_answer()
    {
        HttpResponseMessage response = await AsServer(HttpMethod.Get, "/combat/rules");
        string body = await response.Content.ReadAsStringAsync();

        Assert.Equal(HttpStatusCode.OK, response.StatusCode);

        using (JsonDocument read = JsonDocument.Parse(body))
        {
            Assert.Equal(40, read.RootElement.GetProperty("safeRadiusKm").GetDouble());
            Assert.Equal(120, read.RootElement.GetProperty("contestedRadiusKm").GetDouble());
            Assert.Equal(1, read.RootElement.GetProperty("factionADirection")[0].GetDouble());
            Assert.Equal(TimeSpan.FromSeconds(300).Ticks, read.RootElement.GetProperty("retaliationTicks").GetInt64());
        }

        await KeepForTheClientAsync("CombatRulesAnswer.json", body);
    }

    [Fact]
    public async Task Status_carries_what_judging_a_hit_needs_and_the_client_reads_this_answer()
    {
        // The intruder shot the local a moment ago: the local may answer, and a server they join must know it.
        await using (SpaceMmoDbContext context = _fixture.CreateContext())
        {
            context.AttackRecords.Add(new AttackRecord
            {
                AttackerCharacterId = _intruder, TargetCharacterId = _local, AttackedAt = DateTimeOffset.UtcNow.AddSeconds(-12),
            });

            // And the local has Pinpoint on R (task 231).
            await SeedTreesAsync(context);
            WeaponTreeNode pinpoint = await context.WeaponTreeNodes.SingleAsync(n => n.Key == "pinpoint");

            context.CharacterWeaponNodes.Add(new CharacterWeaponNode
            {
                CharacterId = _local, WeaponTreeNodeId = pinpoint.Id, SkillId = pinpoint.SkillId, EquippedSlot = 1,
            });

            await context.SaveChangesAsync();
        }

        HttpResponseMessage response = await AsServer(HttpMethod.Get, $"/combat/{_local}");
        string body = await response.Content.ReadAsStringAsync();

        using (JsonDocument read = JsonDocument.Parse(body))
        {
            // The Space Orc is Faction B, which is 1 on the wire; nobody here is protected.
            Assert.Equal(1, read.RootElement.GetProperty("faction").GetInt32());
            Assert.False(read.RootElement.GetProperty("protected").GetBoolean());
            Assert.Equal(55, read.RootElement.GetProperty("weapon").GetProperty("damage").GetInt32());
            Assert.Equal(
                new[] { null, "pinpoint", null },
                read.RootElement.GetProperty("weapon").GetProperty("abilities").EnumerateArray().Select(a => a.GetString()));

            JsonElement attack = Assert.Single(read.RootElement.GetProperty("recentAttacks").EnumerateArray());
            Assert.Equal(_intruder, attack.GetProperty("attackerCharacterId").GetInt32());
            Assert.Equal(_local, attack.GetProperty("targetCharacterId").GetInt32());
            Assert.InRange(attack.GetProperty("secondsAgo").GetDouble(), 11.0, 60.0);
        }

        await KeepForTheClientAsync("CombatStatusAnswer.json", body);
    }

    // ── What the game server sends ───────────────────────────────────────────

    [Fact]
    public async Task The_report_the_game_server_builds_is_applied_and_the_client_reads_the_answer()
    {
        string path = Path.Combine([RepositoryRoot(), .. CasesFolder, "FightReportBody.json"]);

        // Written by the client's own test; until that has run there is nothing to send.
        Assert.True(File.Exists(path), $"{path} is written by the client's SpaceMMO.Combat.ReportBodyIsWhatTheApiReads.");

        string sent = MapCharacters(await File.ReadAllTextAsync(path), toDatabase: true);

        // The Predator the report's creature kill names, as content authors it (task 218).
        await using (SpaceMmoDbContext context = _fixture.CreateContext())
        {
            context.CreatureKinds.Add(new CreatureKind
            {
                Key = "creature_rooftop_predator", Name = "Rooftop Predator", Asset = "RooftopPredator",
                Temper = SpaceMMO.Domain.Creatures.CreatureTemper.Hostile, Health = 900, WalkMetresPerSecond = 0.8,
                RunMetresPerSecond = 8.0, NoticeMetres = 20.0, ChaseMetres = 60.0, RespawnSeconds = 300, KillXp = 110,
                AttackClip = "Rake", AttackDamage = 50, AttackEverySeconds = 1.4,
            });

            await context.SaveChangesAsync();
        }

        HttpResponseMessage response = await AsServer(HttpMethod.Post, "/combat/reports", JsonNode.Parse(sent));
        string body = await response.Content.ReadAsStringAsync();

        Assert.Equal(HttpStatusCode.OK, response.StatusCode);

        await using (SpaceMmoDbContext verify = _fixture.CreateContext())
        {
            // The client's report: the local hits the intruder for 55 and then for the 40 they had left, killing them;
            // kills a Predator; and is killed by another.
            Character intruder = await verify.Characters.SingleAsync(c => c.Id == _intruder);
            Assert.Equal(0, intruder.Health);
            Assert.Equal(1, await verify.DeathRecords.CountAsync(d => d.CharacterId == _intruder && d.KillerCharacterId == _local));
            Assert.Equal(1, await verify.DeathRecords.CountAsync(
                d => d.CharacterId == _local && d.KillerCreatureKey == "creature_rooftop_predator" && d.KillerCharacterId == null));
            Assert.True(await verify.AttackRecords.AnyAsync(r => r.AttackerCharacterId == _local && r.TargetCharacterId == _intruder));

            // 7 and 5 for the hits, and the Predator's 110 whole: the rifle has no sibling here to share it with.
            Assert.Equal(
                122,
                await verify.CharacterSkills
                    .Where(s => s.CharacterId == _local && s.Skill!.Key == "laser_rifle")
                    .Select(s => s.Xp)
                    .SingleAsync());
        }

        // Sent again, as a server whose answer was lost would: the same answer, nothing applied twice.
        HttpResponseMessage again = await AsServer(HttpMethod.Post, "/combat/reports", JsonNode.Parse(sent));

        using (JsonDocument read = JsonDocument.Parse(await again.Content.ReadAsStringAsync()))
        {
            Assert.True(read.RootElement.GetProperty("repeat").GetBoolean());
        }

        await using (SpaceMmoDbContext verify = _fixture.CreateContext())
        {
            Assert.Equal(2, await verify.DeathRecords.CountAsync());
        }

        await KeepForTheClientAsync("FightReportAnswer.json", body);
    }

    [Theory]
    [InlineData(-1, false)]
    [InlineData(100_001, false)]
    public async Task A_report_claiming_what_no_hit_could_do_is_refused(int damage, bool killed)
    {
        HttpResponseMessage response = await AsServer(
            HttpMethod.Post, "/combat/reports", JsonNode.Parse(Report(Guid.NewGuid(), damage, killed)));

        Assert.Equal(HttpStatusCode.BadRequest, response.StatusCode);
    }

    [Fact]
    public async Task A_report_with_a_hit_or_fighter_undated_is_refused()
    {
        string undatedHit = Report(Guid.NewGuid(), 10, false).Replace(",\"at\":\"2026-12-13T18:00:00.000Z\"", "", StringComparison.Ordinal);
        string undatedFighter = Report(Guid.NewGuid(), 10, false)
            .Replace("\"fighters\":[]", "\"fighters\":[{\"characterId\":" + _local + ",\"health\":5}]", StringComparison.Ordinal);

        // That the edits took, or this would pass on a report that is fine.
        Assert.DoesNotContain("\"at\"", undatedHit, StringComparison.Ordinal);
        Assert.Contains("\"health\":5", undatedFighter, StringComparison.Ordinal);
        Assert.Equal(HttpStatusCode.BadRequest, (await AsServer(HttpMethod.Post, "/combat/reports", JsonNode.Parse(undatedHit))).StatusCode);
        Assert.Equal(HttpStatusCode.BadRequest, (await AsServer(HttpMethod.Post, "/combat/reports", JsonNode.Parse(undatedFighter))).StatusCode);
    }

    [Fact]
    public async Task A_report_with_no_id_is_refused() =>
        Assert.Equal(
            HttpStatusCode.BadRequest,
            (await AsServer(HttpMethod.Post, "/combat/reports", JsonNode.Parse(Report(Guid.Empty, 10, false)))).StatusCode);

    [Fact]
    public async Task A_stamina_report_with_an_id_is_awarded_once()
    {
        Guid id = Guid.NewGuid();

        await AsServer(HttpMethod.Post, "/combat/stamina", new { characterId = _local, spent = 250, reportId = id });
        await AsServer(HttpMethod.Post, "/combat/stamina", new { characterId = _local, spent = 250, reportId = id });

        await using SpaceMmoDbContext verify = _fixture.CreateContext();

        Assert.Equal(
            250,
            await verify.CharacterSkills
                .Where(s => s.CharacterId == _local && s.Skill!.Key == "stamina")
                .Select(s => s.Xp)
                .SingleAsync());
    }

    private string Report(Guid id, int damage, bool killed) =>
        $$"""
        {"id":"{{id}}","hits":[{"attackerCharacterId":{{_local}},"targetCharacterId":{{_intruder}},"weaponSkillKey":"laser_rifle","damage":{{damage}},"killed":{{(killed ? "true" : "false")}},"at":"2026-12-13T18:00:00.000Z"}],"fighters":[]}
        """;

    /// <summary>Swaps this run's character ids for the stable ones on the wire, or back.</summary>
    private string MapCharacters(string json, bool toDatabase)
    {
        JsonNode root = JsonNode.Parse(json)!;

        (int from, int to)[] pairs = toDatabase
            ? [(LocalOnTheWire, _local), (IntruderOnTheWire, _intruder)]
            : [(_local, LocalOnTheWire), (_intruder, IntruderOnTheWire)];

        int Mapped(int id)
        {
            foreach ((int from, int to) in pairs)
            {
                if (id == from)
                {
                    return to;
                }
            }

            return id;
        }

        void Walk(JsonNode? node)
        {
            switch (node)
            {
                case JsonObject obj:
                    foreach ((string key, JsonNode? value) in obj.ToList())
                    {
                        if (key.EndsWith("haracterId", StringComparison.Ordinal) && value is JsonValue v
                            && v.TryGetValue(out int id))
                        {
                            obj[key] = Mapped(id);
                        }
                        else if (key is "deaths" or "unknown" && value is JsonArray ids)
                        {
                            // Bare character ids, which carry no name to find them by.
                            obj[key] = new JsonArray([.. ids.Select(i => (JsonNode?)Mapped(i!.GetValue<int>()))]);
                        }
                        else
                        {
                            Walk(value);
                        }
                    }

                    break;

                case JsonArray array:
                    foreach (JsonNode? item in array)
                    {
                        Walk(item);
                    }

                    break;
            }
        }

        Walk(root);

        return root.ToJsonString();
    }

    /// <summary>
    /// Writes an answer beside the C++ tests that parse it, made stable (see the class remarks), and fails if that
    /// changed the file, saying to commit it.
    /// </summary>
    private async Task KeepForTheClientAsync(string name, string body)
    {
        JsonNode root = JsonNode.Parse(MapCharacters(body, toDatabase: false))!;

        void Steady(JsonNode? node)
        {
            switch (node)
            {
                case JsonObject obj:
                    foreach ((string key, JsonNode? value) in obj.ToList())
                    {
                        if (key is "secondsAgo" or "secondsSinceCombat" && value is not null)
                        {
                            obj[key] = 12.5;
                        }
                        else if (key is "itemInstanceId" && value is not null)
                        {
                            obj[key] = 1;
                        }
                        else
                        {
                            Steady(value);
                        }
                    }

                    break;

                case JsonArray array:
                    foreach (JsonNode? item in array)
                    {
                        Steady(item);
                    }

                    break;
            }
        }

        Steady(root);

        string kept = root.ToJsonString();
        string path = Path.Combine([RepositoryRoot(), .. CasesFolder, name]);
        string? existing = File.Exists(path) ? await File.ReadAllTextAsync(path) : null;

        if (existing?.TrimEnd() == kept)
        {
            return;
        }

        await File.WriteAllTextAsync(path, kept + "\n", new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));

        Assert.Fail($"{name} {(existing is null ? "did not exist" : "was out of date")} and has been rewritten from what "
            + "the API sends. Commit it, then run the client's SpaceMMO.Combat tests.");
    }

    private static string RepositoryRoot([CallerFilePath] string thisFile = "") =>
        Path.GetFullPath(Path.Combine(Path.GetDirectoryName(thisFile)!, "..", ".."));
}
