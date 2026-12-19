using System.Net;
using System.Net.Http.Headers;
using System.Net.Http.Json;
using System.Text.Json;
using System.Text.Json.Nodes;
using Microsoft.EntityFrameworkCore;
using SpaceMMO.Data;
using SpaceMMO.Data.Content;
using SpaceMMO.Data.Entities;
using SpaceMMO.Domain.Combat;
using SpaceMMO.Domain.Content;
using SpaceMMO.Domain.Progression;
using Xunit;

namespace SpaceMMO.Api.Tests;

/// <summary>
/// A player's own weapon points over the wire (task 231 step 3): who may ask, what a refusal says, and the answer the
/// client's parser is tested against, with the shipped trees in it.
/// </summary>
public sealed partial class CombatEndpointTests
{
    private static readonly string[] JustVent = ["vent"];

    private static string TreePath(int characterId) => $"/characters/{characterId}/weapons/laser_rifle/tree";

    [Fact]
    public async Task A_player_spends_equips_and_resets_and_the_client_reads_this_answer()
    {
        (string token, int characterId) = await RiflemanAsync("spender@example.com");
        string tree = TreePath(characterId);

        // As the client sends it: what it builds is what its own test wrote.
        string sent = await File.ReadAllTextAsync(Path.Combine([RepositoryRoot(), .. CasesFolder, "WeaponBuildApplyBody.json"]));
        HttpResponseMessage applied = await AsPlayer(HttpMethod.Post, $"{tree}/apply", token, JsonNode.Parse(sent));
        string body = await applied.Content.ReadAsStringAsync();

        Assert.Equal(HttpStatusCode.OK, applied.StatusCode);

        using (JsonDocument read = JsonDocument.Parse(body))
        {
            JsonElement root = read.RootElement;
            Assert.Equal("pinpoint pinpoint_exposed", string.Join(' ', root.GetProperty("taken").EnumerateArray().Select(t => t.GetString())));
            Assert.Equal(new[] { null, "pinpoint", null }, root.GetProperty("equipped").EnumerateArray().Select(t => t.GetString()));
            Assert.Equal(1_000_00, root.GetProperty("resetMinorUnits").GetInt64());
            Assert.Equal(WeaponTree.LevelOfPoint(root.GetProperty("points").GetInt32() + 1), root.GetProperty("nextPointLevel").GetInt32());
        }

        await KeepForTheClientAsync("WeaponBuildAnswer.json", body);

        // The skills screen opens a tree for the skills that say they have one, and no other.
        using (JsonDocument skills = JsonDocument.Parse(
            await (await AsPlayer(HttpMethod.Get, $"/characters/{characterId}/skills", token)).Content.ReadAsStringAsync()))
        {
            Assert.Equal("laser_rifle", Assert.Single(
                skills.RootElement.EnumerateArray(), s => s.GetProperty("hasTree").GetBoolean()).GetProperty("key").GetString());
            await KeepForTheClientAsync("SkillsAnswer.json", skills.RootElement.GetRawText());
        }

        HttpResponseMessage poor = await AsPlayer(HttpMethod.Post, $"{tree}/reset", token, new { resetMinorUnits = 0 });
        Assert.Equal(HttpStatusCode.Conflict, poor.StatusCode);
        Assert.Contains("\"price_changed\"", await poor.Content.ReadAsStringAsync(), StringComparison.Ordinal);

        await using (SpaceMmoDbContext context = _fixture.CreateContext())
        {
            (await context.Characters.SingleAsync(c => c.Id == characterId)).Balance = Domain.Economy.Credits.FromWholeCredits(1_000);
            await context.SaveChangesAsync();
        }

        HttpResponseMessage reset = await AsPlayer(HttpMethod.Post, $"{tree}/reset", token, new { resetMinorUnits = 1_000_00 });
        Assert.Equal(HttpStatusCode.OK, reset.StatusCode);

        using JsonDocument after = JsonDocument.Parse(await reset.Content.ReadAsStringAsync());
        Assert.Equal(0, after.RootElement.GetProperty("taken").GetArrayLength());
    }

    [Fact]
    public async Task Nobody_spends_anothers_points()
    {
        (string token, int characterId) = await RiflemanAsync("owner@example.com");
        (string thief, _) = await RiflemanAsync("thief@example.com", seed: false);
        string tree = TreePath(characterId);

        foreach (string who in new[] { thief, "nobody" })
        {
            Assert.False((await AsPlayer(HttpMethod.Get, $"{tree}/", who)).IsSuccessStatusCode);
            Assert.False((await AsPlayer(HttpMethod.Post, $"{tree}/apply", who, new { take = JustVent })).IsSuccessStatusCode);
            Assert.False((await AsPlayer(HttpMethod.Post, $"{tree}/reset", who, new { resetMinorUnits = 1_000_00 })).IsSuccessStatusCode);
        }

        using JsonDocument read = JsonDocument.Parse(
            await (await AsPlayer(HttpMethod.Get, $"{tree}/", token)).Content.ReadAsStringAsync());
        Assert.Equal(0, read.RootElement.GetProperty("taken").GetArrayLength());

        string unknown = $"/characters/{characterId}/weapons/mining/tree/";
        Assert.Equal(HttpStatusCode.NotFound, (await AsPlayer(HttpMethod.Get, unknown, token)).StatusCode);
    }

    /// <summary>A signed-in character at Laser Rifle 30, with the shipped trees seeded.</summary>
    private async Task<(string Token, int CharacterId)> RiflemanAsync(string email, bool seed = true)
    {
        HttpResponseMessage registered = await _client.PostAsJsonAsync(
            new Uri("/accounts/register", UriKind.Relative), new { email, password = "a-sufficiently-long-password" });
        registered.EnsureSuccessStatusCode();
        string token = (await registered.Content.ReadFromJsonAsync<JsonDocument>())!.RootElement.GetProperty("token").GetString()!;

        HttpResponseMessage created = await AsPlayer(
            HttpMethod.Post, "/characters/", token, new { name = email[..email.IndexOf('@', StringComparison.Ordinal)], race = 0 });
        created.EnsureSuccessStatusCode();
        int characterId = (await created.Content.ReadFromJsonAsync<JsonDocument>())!.RootElement.GetProperty("id").GetInt32();

        await using SpaceMmoDbContext context = _fixture.CreateContext();

        if (seed)
        {
            await SeedTreesAsync(context);
        }

        context.CharacterSkills.Add(new CharacterSkill
        {
            CharacterId = characterId,
            SkillId = await context.Skills.Where(s => s.Key == "laser_rifle").Select(s => s.Id).SingleAsync(),
            Xp = SkillCurve.XpForLevel(30),
        });

        await context.SaveChangesAsync();

        return (token, characterId);
    }

    /// <summary>The shipped pack's trees over this class's own skills.</summary>
    private static async Task SeedTreesAsync(SpaceMmoDbContext context)
    {
        ContentPack pack = await ContentLoader.ReadAsync(Path.Combine(RepositoryRoot(), "data"));
        int skillId = await context.Skills.Where(s => s.Key == "laser_rifle").Select(s => s.Id).SingleAsync();
        int ordinal = 0;

        foreach (WeaponTreeContent tree in pack.WeaponTrees.Single(t => t.Skill == "laser_rifle").Trees)
        {
            foreach (WeaponNodeContent node in tree.Nodes)
            {
                context.WeaponTreeNodes.Add(new WeaponTreeNode
                {
                    SkillId = skillId, Key = node.Key, Name = node.Name, TreeKey = tree.Key, TreeName = tree.Name,
                    TreeTheme = tree.Theme, CooldownSeconds = node.CooldownSeconds,
                    Kind = node.Kind, Upgrades = node.Upgrades, Effect = node.Effect, Ordinal = ordinal++,
                });
            }
        }

        await context.SaveChangesAsync();
    }

    private async Task<HttpResponseMessage> AsPlayer(HttpMethod method, string path, string token, object? body = null)
    {
        using var request = new HttpRequestMessage(method, new Uri(path, UriKind.Relative));
        request.Headers.Authorization = new AuthenticationHeaderValue("Bearer", token);

        if (body is not null)
        {
            request.Content = JsonContent.Create(body);
        }

        return await _client.SendAsync(request);
    }
}
