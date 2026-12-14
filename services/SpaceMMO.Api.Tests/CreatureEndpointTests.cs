using System.Net;
using System.Net.Http.Json;
using System.Runtime.CompilerServices;
using System.Text;
using SpaceMMO.Api.Endpoints;
using SpaceMMO.Data;
using SpaceMMO.Data.Content;
using SpaceMMO.Domain.Content;
using Xunit;

namespace SpaceMMO.Api.Tests;

/// <summary>
/// <c>/world/creatures</c>, which the game server spawns from (task 216), served from the shipped content.
/// </summary>
/// <remarks>
/// <para>
/// Seeds the real <c>data/</c> and reads the answer back against it, so a field the loader or the endpoint drops shows
/// here rather than as a creature standing in the wrong place.
/// </para>
/// <para>
/// <strong>And keeps the answer, for the client.</strong> The exact body the API sends is written to
/// <see cref="CapturedPath"/>, beside the C++ test that parses it, so the client's parser is tested against what the
/// API actually sends, not a hand-built copy (CLAUDE.md: feed in the real value). If the answer changes, the file is
/// rewritten and this fails, saying to commit it, as the combat cases do.
/// </para>
/// </remarks>
[Collection(SharedApiDatabase.Name)]
public sealed class CreatureEndpointTests(ApiDatabaseFixture fixture) : IAsyncLifetime, IDisposable
{
    private static readonly string[] CapturedPath =
        ["client", "Source", "SpaceMMOBackend", "Private", "Tests", "Cases", "WorldCreatures.json"];

    private readonly ApiDatabaseFixture _fixture = fixture;

    private ApiFactory _factory = null!;
    private HttpClient _client = null!;

    public async Task InitializeAsync()
    {
        await _fixture.ResetAsync();

        await using SpaceMmoDbContext context = _fixture.CreateContext();
        await new ContentLoader(context).LoadAsync(Path.Combine(RepositoryRoot(), "data"));

        _factory = new ApiFactory(_fixture.ConnectionString);
        _client = _factory.CreateClient();
    }

    public Task DisposeAsync() => Task.CompletedTask;

    public void Dispose()
    {
        _client?.Dispose();
        _factory?.Dispose();
    }

    [Fact]
    public async Task The_shipped_creatures_are_served_as_authored()
    {
        // No token, like the bodies and deposits.
        HttpResponseMessage response = await _client.GetAsync("/world/creatures");

        Assert.Equal(HttpStatusCode.OK, response.StatusCode);

        CreaturesResponse served = (await response.Content.ReadFromJsonAsync<CreaturesResponse>())!;
        ContentPack pack = await ContentLoader.ReadAsync(Path.Combine(RepositoryRoot(), "data"));

        Assert.NotEmpty(pack.Creatures);
        Assert.Equal(pack.Creatures.Count, served.Creatures.Count);
        Assert.Equal(pack.CreatureZones.Count, served.Zones.Count);

        foreach (CreatureContent authored in pack.Creatures)
        {
            CreatureKindResponse kind = Assert.Single(served.Creatures, k => k.Key == authored.Key);

            Assert.Equal(
                new CreatureKindResponse(
                    authored.Key, authored.Name, authored.Asset, authored.Temper.ToString(), authored.Health,
                    authored.WalkMetresPerSecond, authored.RunMetresPerSecond, authored.NoticeMetres,
                    authored.ChaseMetres, authored.RespawnSeconds, authored.Attack!.Clip, authored.Attack.Damage,
                    authored.Attack.EverySeconds),
                kind);
        }

        foreach (CreatureZoneContent authored in pack.CreatureZones)
        {
            CreatureZoneResponse zone = Assert.Single(served.Zones, z => z.Key == authored.Key);
            double length = Math.Sqrt(authored.Direction.Sum(c => c * c));

            Assert.Equal(authored.Body, zone.BodyKey);
            Assert.Equal(authored.Creature, zone.CreatureKey);
            Assert.Equal(authored.Count, zone.Count);
            Assert.Equal(authored.RadiusMetres, zone.RadiusMetres);
            Assert.Equal(authored.Direction[0] / length, zone.DirectionX, 12);
            Assert.Equal(authored.Direction[1] / length, zone.DirectionY, 12);
            Assert.Equal(authored.Direction[2] / length, zone.DirectionZ, 12);
        }
    }

    [Fact]
    public async Task The_client_tests_against_the_answer_the_API_sends()
    {
        string body = await _client.GetStringAsync("/world/creatures");
        string path = Path.Combine([RepositoryRoot(), .. CapturedPath]);
        string? existing = File.Exists(path) ? await File.ReadAllTextAsync(path) : null;

        if (existing?.TrimEnd() == body)
        {
            return;
        }

        Directory.CreateDirectory(Path.GetDirectoryName(path)!);
        await File.WriteAllTextAsync(path, body + "\n", new UTF8Encoding(encoderShouldEmitUTF8Identifier: false));

        Assert.Fail(
            $"{string.Join('/', CapturedPath)} {(existing is null ? "did not exist" : "was out of date")} and has been "
            + "rewritten from what /world/creatures sends. Commit it, then run the client's "
            + "SpaceMMO.Protocol.ParsesTheCreaturesTheApiSends.");
    }

    /// <summary>
    /// The repository, found from this source file rather than the test binary, which may be built anywhere: the
    /// API's tests are built outside the tree while Joe's API holds its own folder.
    /// </summary>
    private static string RepositoryRoot([CallerFilePath] string thisFile = "") =>
        Path.GetFullPath(Path.Combine(Path.GetDirectoryName(thisFile)!, "..", ".."));
}
