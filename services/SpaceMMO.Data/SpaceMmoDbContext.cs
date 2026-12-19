using Microsoft.EntityFrameworkCore;
using Microsoft.EntityFrameworkCore.Metadata;
using Microsoft.EntityFrameworkCore.Storage.ValueConversion;
using SpaceMMO.Data.Conversions;
using SpaceMMO.Data.Diagnostics;
using SpaceMMO.Data.Entities;
using SpaceMMO.Domain.Economy;

namespace SpaceMMO.Data;

/// <summary>
/// The persistence model, per economy-design and ADR-0003.
/// </summary>
/// <remarks>
/// <para>
/// Three conventions applied model-wide, each for a specific reason:
/// </para>
/// <list type="bullet">
/// <item><see cref="Credits"/> stores as <c>bigint</c> minor units.</item>
/// <item>Enums store as strings, so the database is readable during hand-querying.</item>
/// <item>
/// Foreign keys use <see cref="DeleteBehavior.Restrict"/> rather than EF's default cascade. In
/// a database holding player wealth, a cascade is a way to destroy assets by accident.
/// </item>
/// </list>
/// <para>
/// Snake-case table and column naming comes from <c>UseSnakeCaseNamingConvention</c>, so the
/// schema matches the names used in the design documents.
/// </para>
/// </remarks>
public class SpaceMmoDbContext(DbContextOptions<SpaceMmoDbContext> options) : DbContext(options)
{
    /// <summary>Max length for enum-as-string columns. Longest current value is 21 characters.</summary>
    private const int EnumColumnLength = 48;

    private const int KeyLength = 64;
    private const int NameLength = 128;

    public DbSet<Account> Accounts => Set<Account>();

    public DbSet<Character> Characters => Set<Character>();

    public DbSet<Skill> Skills => Set<Skill>();

    public DbSet<CharacterSkill> CharacterSkills => Set<CharacterSkill>();

    public DbSet<WeaponTreeNode> WeaponTreeNodes => Set<WeaponTreeNode>();

    public DbSet<CharacterWeaponNode> CharacterWeaponNodes => Set<CharacterWeaponNode>();

    public DbSet<ItemDef> ItemDefs => Set<ItemDef>();

    public DbSet<Recipe> Recipes => Set<Recipe>();

    public DbSet<RecipeInput> RecipeInputs => Set<RecipeInput>();

    public DbSet<Inventory> Inventories => Set<Inventory>();

    public DbSet<InventoryItem> InventoryItems => Set<InventoryItem>();

    public DbSet<ItemInstance> ItemInstances => Set<ItemInstance>();

    public DbSet<RepairTab> RepairTabs => Set<RepairTab>();

    public DbSet<StarSystem> StarSystems => Set<StarSystem>();

    public DbSet<Body> Bodies => Set<Body>();

    public DbSet<Station> Stations => Set<Station>();

    public DbSet<CreatureKind> CreatureKinds => Set<CreatureKind>();

    public DbSet<CreatureZone> CreatureZones => Set<CreatureZone>();

    public DbSet<ResourceNode> ResourceNodes => Set<ResourceNode>();

    public DbSet<ResourceNodeState> ResourceNodeStates => Set<ResourceNodeState>();

    public DbSet<MarketOrder> MarketOrders => Set<MarketOrder>();

    public DbSet<Trade> Trades => Set<Trade>();

    public DbSet<IndustryJob> IndustryJobs => Set<IndustryJob>();

    public DbSet<IndustryJobInput> IndustryJobInputs => Set<IndustryJobInput>();

    public DbSet<QuestDef> QuestDefs => Set<QuestDef>();

    public DbSet<QuestStep> QuestSteps => Set<QuestStep>();

    public DbSet<CharacterQuest> CharacterQuests => Set<CharacterQuest>();

    public DbSet<Bounty> Bounties => Set<Bounty>();

    public DbSet<LedgerEntry> LedgerEntries => Set<LedgerEntry>();

    public DbSet<CharacterFaucetDaily> CharacterFaucetDailies => Set<CharacterFaucetDaily>();

    public DbSet<DeathRecord> DeathRecords => Set<DeathRecord>();

    public DbSet<DeathLoss> DeathLosses => Set<DeathLoss>();

    public DbSet<LootContainer> LootContainers => Set<LootContainer>();

    public DbSet<LootContainerItem> LootContainerItems => Set<LootContainerItem>();

    public DbSet<AttackRecord> AttackRecords => Set<AttackRecord>();

    public DbSet<AppliedReport> AppliedReports => Set<AppliedReport>();

    /// <summary>
    /// Every context counts its round trips (task 198), so a tally works the same in the API, the tests and the
    /// seed, whichever of them built the options.
    /// </summary>
    protected override void OnConfiguring(DbContextOptionsBuilder optionsBuilder)
    {
        ArgumentNullException.ThrowIfNull(optionsBuilder);

        optionsBuilder.AddInterceptors(RoundTripInterceptors.All);

        base.OnConfiguring(optionsBuilder);
    }

    protected override void ConfigureConventions(ModelConfigurationBuilder configurationBuilder)
    {
        ArgumentNullException.ThrowIfNull(configurationBuilder);

        configurationBuilder.Properties<Credits>().HaveConversion<CreditsConverter>();

        base.ConfigureConventions(configurationBuilder);
    }

    protected override void OnModelCreating(ModelBuilder modelBuilder)
    {
        ArgumentNullException.ThrowIfNull(modelBuilder);

        ConfigureUniverse(modelBuilder);
        ConfigureCharacters(modelBuilder);
        ConfigureItems(modelBuilder);
        ConfigureMarket(modelBuilder);
        ConfigureQuests(modelBuilder);
        ConfigureLedger(modelBuilder);

        ApplyEnumAsStringConvention(modelBuilder);
        ApplyRestrictDeleteConvention(modelBuilder);

        base.OnModelCreating(modelBuilder);
    }

    // ── Model-wide conventions ───────────────────────────────────────────────

    /// <summary>
    /// Stores every enum as a string rather than an integer.
    /// </summary>
    /// <remarks>
    /// Done as a sweep rather than per property so it cannot miss one. A single enum column
    /// stored as an integer while the rest are strings would be a confusing inconsistency to
    /// discover months later, mid-query.
    /// </remarks>
    private static void ApplyEnumAsStringConvention(ModelBuilder modelBuilder)
    {
        foreach (IMutableEntityType entityType in modelBuilder.Model.GetEntityTypes())
        {
            foreach (IMutableProperty property in entityType.GetProperties())
            {
                Type type = Nullable.GetUnderlyingType(property.ClrType) ?? property.ClrType;

                if (!type.IsEnum)
                {
                    continue;
                }

                Type converterType = typeof(EnumToStringConverter<>).MakeGenericType(type);
                property.SetValueConverter((ValueConverter)Activator.CreateInstance(converterType)!);
                property.SetMaxLength(EnumColumnLength);
            }
        }
    }

    /// <summary>
    /// Replaces EF's default cascade delete with restrict on every relationship.
    /// </summary>
    /// <remarks>
    /// Deleting a character should not silently erase their ledger history, and deleting an
    /// item definition should fail loudly rather than removing every instance players own.
    /// Anything genuinely worth cascading can opt in explicitly.
    /// </remarks>
    private static void ApplyRestrictDeleteConvention(ModelBuilder modelBuilder)
    {
        foreach (IMutableForeignKey foreignKey in modelBuilder.Model
            .GetEntityTypes()
            .SelectMany(e => e.GetForeignKeys()))
        {
            foreignKey.DeleteBehavior = DeleteBehavior.Restrict;
        }
    }

    // ── Universe ─────────────────────────────────────────────────────────────

    private static void ConfigureUniverse(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<StarSystem>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.HasIndex(e => e.Key).IsUnique();

            // Systems are located by position for nearest-neighbour and warp-range queries.
            entity.HasIndex(e => new { e.GalaxyX, e.GalaxyY, e.GalaxyZ });
        });

        modelBuilder.Entity<Body>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.HasIndex(e => e.Key).IsUnique();
            entity.HasIndex(e => e.StarSystemId);

            entity.HasOne(e => e.StarSystem)
                .WithMany(s => s.Bodies)
                .HasForeignKey(e => e.StarSystemId);

            entity.ToTable(t => t.HasCheckConstraint(
                "ck_bodies_radius_positive", "radius_km > 0"));
        });

        modelBuilder.Entity<Station>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.HasIndex(e => e.Key).IsUnique();
            entity.HasIndex(e => e.StarSystemId);

            entity.HasOne(e => e.StarSystem)
                .WithMany(s => s.Stations)
                .HasForeignKey(e => e.StarSystemId);

            entity.HasOne(e => e.Body)
                .WithMany(b => b.Stations)
                .HasForeignKey(e => e.BodyId);
        });

        modelBuilder.Entity<ResourceNode>(entity =>
        {
            entity.HasIndex(e => e.Key).IsUnique();

            // The gathering hot path: "what can I mine on this body?"
            entity.HasIndex(e => new { e.BodyId, e.ItemDefId });

            entity.HasOne(e => e.Skill).WithMany().HasForeignKey(e => e.SkillId);

            entity.HasOne(e => e.RequiredToolItemDef)
                .WithMany()
                .HasForeignKey(e => e.RequiredToolItemDefId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_resource_nodes_max_positive", "quantity_max > 0");
                t.HasCheckConstraint(
                    "ck_resource_nodes_respawn_positive", "respawn_seconds > 0");
                t.HasCheckConstraint(
                    "ck_resource_nodes_level_in_range", "required_level BETWEEN 1 AND 99");

                // A deposit with no direction has no point on its body to be at, and normalising
                // a zero vector downstream would put it at no position at all.
                t.HasCheckConstraint(
                    "ck_resource_nodes_direction_nonzero",
                    "direction_x <> 0 OR direction_y <> 0 OR direction_z <> 0");
            });
        });

        modelBuilder.Entity<CreatureKind>(entity =>
        {
            entity.HasIndex(e => e.Key).IsUnique();

            // What the validator refuses, held by the table as well, as a deposit's are.
            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_creature_kinds_health_positive", "health > 0");
                t.HasCheckConstraint(
                    "ck_creature_kinds_speeds",
                    "walk_metres_per_second > 0 AND run_metres_per_second >= walk_metres_per_second");
                t.HasCheckConstraint("ck_creature_kinds_notice_positive", "notice_metres > 0");
                t.HasCheckConstraint("ck_creature_kinds_chase_not_negative", "chase_metres >= 0");
                t.HasCheckConstraint("ck_creature_kinds_respawn_positive", "respawn_seconds > 0");
                t.HasCheckConstraint("ck_creature_kinds_kill_xp_not_negative", "kill_xp >= 0");
                t.HasCheckConstraint(
                    "ck_creature_kinds_attack", "attack_damage > 0 AND attack_every_seconds > 0 AND attack_clip <> ''");
            });
        });

        modelBuilder.Entity<CreatureZone>(entity =>
        {
            entity.HasIndex(e => e.Key).IsUnique();

            entity.HasOne(e => e.CreatureKind).WithMany().HasForeignKey(e => e.CreatureKindId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_creature_zones_count_in_range", "count BETWEEN 1 AND 20");
                t.HasCheckConstraint("ck_creature_zones_radius_positive", "radius_metres > 0");
                t.HasCheckConstraint(
                    "ck_creature_zones_direction_nonzero",
                    "direction_x <> 0 OR direction_y <> 0 OR direction_z <> 0");
            });
        });

        modelBuilder.Entity<ResourceNodeState>(entity =>
        {
            entity.HasOne(e => e.ResourceNode)
                .WithMany(n => n.States)
                .HasForeignKey(e => e.ResourceNodeId);

            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);

            // Two partial unique indexes rather than one over a nullable column, because Postgres
            // treats NULLs as distinct and would happily allow several shared pools for one node.
            // The first guarantees a shared node has exactly one; the second gives a
            // per-character node exactly one row per gatherer.
            entity.HasIndex(e => e.ResourceNodeId)
                .IsUnique()
                .HasFilter("character_id IS NULL")
                .HasDatabaseName("ix_resource_node_states_shared_pool");

            entity.HasIndex(e => new { e.ResourceNodeId, e.CharacterId })
                .IsUnique()
                .HasFilter("character_id IS NOT NULL")
                .HasDatabaseName("ix_resource_node_states_per_character");

            // Drives nothing on the hot path, but makes "what is currently depleted?" cheap for
            // operational queries and for EconSim.
            entity.HasIndex(e => e.RespawnAt).HasFilter("respawn_at IS NOT NULL");

            entity.ToTable(t => t.HasCheckConstraint(
                "ck_resource_node_states_remaining_non_negative", "quantity_remaining >= 0"));
        });
    }

    // ── Characters and progression ───────────────────────────────────────────

    private static void ConfigureCharacters(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<Account>(entity =>
        {
            entity.Property(e => e.Email).HasMaxLength(320);
            entity.Property(e => e.PasswordHash).HasMaxLength(256);

            // Case-insensitive uniqueness: the database is C-collated, so fold explicitly
            // rather than relying on collation behaviour.
            entity.HasIndex(e => e.Email).IsUnique();
        });

        modelBuilder.Entity<Character>(entity =>
        {
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.HasIndex(e => e.Name).IsUnique();
            entity.HasIndex(e => e.AccountId);

            entity.HasOne(e => e.Account)
                .WithMany(a => a.Characters)
                .HasForeignKey(e => e.AccountId);

            // Faction is intentionally absent from the entity, not merely unmapped: it is
            // derived from Race via Races.FactionFor, so no row can contradict it.
            entity.HasOne(e => e.HomeBody)
                .WithMany()
                .HasForeignKey(e => e.HomeBodyId);

            entity.HasOne(e => e.LastDockedStation)
                .WithMany()
                .HasForeignKey(e => e.LastDockedStationId)
                .OnDelete(DeleteBehavior.SetNull);

            entity.ToTable(t => t.HasCheckConstraint("ck_characters_health_non_negative", "health IS NULL OR health >= 0"));
        });

        modelBuilder.Entity<Skill>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.HasIndex(e => e.Key).IsUnique();
        });

        modelBuilder.Entity<CharacterSkill>(entity =>
        {
            entity.HasKey(e => new { e.CharacterId, e.SkillId });

            entity.HasOne(e => e.Character)
                .WithMany(c => c.Skills)
                .HasForeignKey(e => e.CharacterId);

            entity.HasOne(e => e.Skill)
                .WithMany()
                .HasForeignKey(e => e.SkillId);

            // Level is derived from XP (ADR-0004), so negative XP is not a low level — it is
            // a bug that would throw the moment anything read it.
            entity.ToTable(t => t.HasCheckConstraint("ck_character_skills_xp_non_negative", "xp >= 0"));
        });

        modelBuilder.Entity<WeaponTreeNode>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.Property(e => e.TreeKey).HasMaxLength(KeyLength);
            entity.Property(e => e.TreeName).HasMaxLength(NameLength);
            entity.Property(e => e.TreeTheme).HasMaxLength(NameLength);
            entity.Property(e => e.Upgrades).HasMaxLength(KeyLength);
            entity.HasOne(e => e.Skill).WithMany().HasForeignKey(e => e.SkillId);
            entity.HasIndex(e => new { e.SkillId, e.Key }).IsUnique();
        });

        modelBuilder.Entity<CharacterWeaponNode>(entity =>
        {
            entity.HasKey(e => new { e.CharacterId, e.WeaponTreeNodeId });
            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);
            entity.HasOne(e => e.WeaponTreeNode).WithMany().HasForeignKey(e => e.WeaponTreeNodeId);
            entity.HasOne(e => e.Skill).WithMany().HasForeignKey(e => e.SkillId);

            // Nulls are distinct in Postgres, so any number of nodes may be on no key.
            entity.HasIndex(e => new { e.CharacterId, e.SkillId, e.EquippedSlot }).IsUnique();
            entity.ToTable(t => t.HasCheckConstraint("ck_character_weapon_nodes_slot", "equipped_slot BETWEEN 0 AND 2"));
        });
    }

    // ── Items, recipes, inventories ──────────────────────────────────────────

    private static void ConfigureItems(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<ItemDef>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.Property(e => e.Family).HasMaxLength(KeyLength);
            entity.HasIndex(e => e.Key).IsUnique();

            // Derived from Category; a stored copy could contradict it.
            entity.Ignore(e => e.IsStackable);

            entity.HasOne(e => e.WeaponSkill)
                .WithMany()
                .HasForeignKey(e => e.WeaponSkillId);

            entity.ToTable(t => t.HasCheckConstraint(
                "ck_item_defs_volume_positive", "volume_m3 > 0"));
        });

        modelBuilder.Entity<Recipe>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.HasIndex(e => e.Key).IsUnique();
            entity.HasIndex(e => e.OutputItemDefId);

            entity.HasOne(e => e.OutputItemDef).WithMany().HasForeignKey(e => e.OutputItemDefId);
            entity.HasOne(e => e.Skill).WithMany().HasForeignKey(e => e.SkillId);
            entity.HasOne(e => e.RequiredToolItemDef).WithMany().HasForeignKey(e => e.RequiredToolItemDefId);
            entity.HasOne(e => e.MainInputItemDef).WithMany().HasForeignKey(e => e.MainInputItemDefId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_recipes_output_positive", "output_quantity > 0");
                t.HasCheckConstraint("ck_recipes_level_in_range", "required_level BETWEEN 1 AND 99");
                t.HasCheckConstraint("ck_recipes_job_seconds_positive", "job_seconds > 0");
            });
        });

        modelBuilder.Entity<RecipeInput>(entity =>
        {
            entity.HasKey(e => new { e.RecipeId, e.ItemDefId });

            entity.HasOne(e => e.Recipe)
                .WithMany(r => r.Inputs)
                .HasForeignKey(e => e.RecipeId);

            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            entity.ToTable(t => t.HasCheckConstraint("ck_recipe_inputs_quantity_positive", "quantity > 0"));
        });

        modelBuilder.Entity<Inventory>(entity =>
        {
            entity.HasIndex(e => e.CharacterId);
            entity.HasIndex(e => e.StationId);

            entity.HasOne(e => e.Character)
                .WithMany(c => c.Inventories)
                .HasForeignKey(e => e.CharacterId);

            entity.HasOne(e => e.Station).WithMany().HasForeignKey(e => e.StationId);

            entity.HasOne(e => e.ShipItemInstance)
                .WithMany()
                .HasForeignKey(e => e.ShipItemInstanceId);

            // One station hangar per character per station. Without this, two concurrent
            // get-or-create calls would each create a hangar and the character's goods would end
            // up split across two containers, one of which nothing would ever look in.
            // Ship holds and carried inventories have a null station id, and Postgres treats
            // NULLs as distinct, so this correctly permits many of those.
            entity.HasIndex(e => new { e.CharacterId, e.StationId, e.Kind }).IsUnique();

            entity.ToTable(t => t.HasCheckConstraint(
                "ck_inventories_capacity_non_negative", "capacity_m3 >= 0"));
        });

        modelBuilder.Entity<InventoryItem>(entity =>
        {
            // Style is in the key (ADR-0008, task 187): Terran and Martian plate in one hangar are
            // two stacks with two cost bases.
            entity.HasKey(e => new { e.InventoryId, e.ItemDefId, e.Style });

            entity.HasOne(e => e.Inventory)
                .WithMany(i => i.StackedItems)
                .HasForeignKey(e => e.InventoryId);

            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            entity.ToTable(t =>
            {
                // A zero-quantity stack should be deleted, not stored. Enforcing this keeps
                // "does the player have any?" from needing to also ask "but is it more than none?"
                t.HasCheckConstraint("ck_inventory_items_quantity_positive", "quantity > 0");

                // Cost basis feeds insurance acquisition values, so a negative one would be an
                // exploit rather than merely odd data (ADR-0006).
                t.HasCheckConstraint("ck_inventory_items_cost_basis_non_negative", "cost_basis >= 0");
            });
        });

        modelBuilder.Entity<ItemInstance>(entity =>
        {
            entity.HasIndex(e => e.InventoryId);

            // One item to a slot (task 193). Partial, since every item not equipped has no slot.
            entity.HasIndex(e => new { e.InventoryId, e.EquippedSlot })
                .IsUnique()
                .HasFilter("equipped_slot IS NOT NULL")
                .HasDatabaseName("ix_item_instances_one_per_slot");
            entity.HasIndex(e => e.ItemDefId);

            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            entity.HasOne(e => e.Inventory)
                .WithMany(i => i.Instances)
                .HasForeignKey(e => e.InventoryId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint(
                    "ck_item_instances_condition_in_range", "condition BETWEEN 0 AND 100");

                // Task 196. Condition never above the maximum's whole part: a repair brings it there, and a death
                // only takes it down.
                t.HasCheckConstraint(
                    "ck_item_instances_max_condition_in_range", "max_condition_hundredths BETWEEN 0 AND 10000");
                t.HasCheckConstraint(
                    "ck_item_instances_condition_within_max", "condition * 100 <= max_condition_hundredths");

                // Insurance payouts are pegged to this value, so a negative one would be an
                // exploit rather than merely odd data (ADR-0006).
                t.HasCheckConstraint(
                    "ck_item_instances_acquisition_non_negative", "acquisition_value >= 0");
            });
        });

        modelBuilder.Entity<RepairTab>(entity =>
        {
            entity.HasKey(e => new { e.ItemInstanceId, e.ItemDefId });

            entity.HasOne(e => e.ItemInstance).WithMany().HasForeignKey(e => e.ItemInstanceId);
            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            // Under a whole unit: a whole one is charged the moment it is owed (task 196).
            entity.ToTable(t => t.HasCheckConstraint(
                "ck_repair_tabs_owed_under_a_unit", "owed_ten_thousandths BETWEEN 0 AND 9999"));
        });
    }

    // ── Market and industry ──────────────────────────────────────────────────

    private static void ConfigureMarket(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<MarketOrder>(entity =>
        {
            entity.HasOne(e => e.Station).WithMany().HasForeignKey(e => e.StationId);
            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);
            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);

            // The order book query, and the most performance-critical index in the schema:
            // matching walks this in price order for one station and item.
            entity.HasIndex(e => new { e.StationId, e.ItemDefId, e.Side, e.Price })
                .HasFilter("quantity_remaining > 0 AND cancelled_at IS NULL");

            entity.HasIndex(e => e.CharacterId);
            entity.HasIndex(e => e.ExpiresAt).HasFilter("cancelled_at IS NULL");

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_market_orders_price_positive", "price > 0");
                t.HasCheckConstraint(
                    "ck_market_orders_quantity_original_positive", "quantity_original > 0");
                t.HasCheckConstraint(
                    "ck_market_orders_quantity_remaining_in_range",
                    "quantity_remaining >= 0 AND quantity_remaining <= quantity_original");

                t.HasCheckConstraint(
                    "ck_market_orders_escrow_non_negative", "escrowed_credits >= 0");

                t.HasCheckConstraint(
                    "ck_market_orders_reserved_non_negative", "reserved_quantity >= 0");

                // Escrow belongs to buy orders and reserved goods to sell orders, never the
                // other way round. Enforced here because a sell order holding credits would
                // mean money was locked with nothing to release it.
                t.HasCheckConstraint(
                    "ck_market_orders_escrow_matches_side",
                    "(side = 'Buy' AND reserved_quantity = 0) OR "
                    + "(side = 'Sell' AND escrowed_credits = 0)");

                // A sell order holds goods of one style and a buy order takes any (task 187). A
                // sell order with none would leave a cancel nowhere to return its goods to.
                t.HasCheckConstraint(
                    "ck_market_orders_style_matches_side",
                    "(side = 'Buy' AND style IS NULL) OR (side = 'Sell' AND style IS NOT NULL)");
            });
        });

        modelBuilder.Entity<Trade>(entity =>
        {
            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            // Price history for market UI and for EconSim's price-convergence invariant.
            entity.HasIndex(e => new { e.ItemDefId, e.ExecutedAt });
            entity.HasIndex(e => new { e.StationId, e.ExecutedAt });

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_trades_quantity_positive", "quantity > 0");
                t.HasCheckConstraint("ck_trades_price_positive", "price > 0");
                t.HasCheckConstraint("ck_trades_sales_tax_non_negative", "sales_tax >= 0");
            });
        });

        modelBuilder.Entity<IndustryJob>(entity =>
        {
            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);
            entity.HasOne(e => e.Recipe).WithMany().HasForeignKey(e => e.RecipeId);
            entity.HasOne(e => e.Station).WithMany().HasForeignKey(e => e.StationId);

            entity.HasIndex(e => new { e.CharacterId, e.State });

            // Drives the completion sweep, so it is filtered to jobs that can still complete.
            entity.HasIndex(e => e.CompletesAt).HasFilter("state = 'Running'");

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_industry_jobs_runs_positive", "runs > 0");
                t.HasCheckConstraint("ck_industry_jobs_fee_non_negative", "fee_paid >= 0");
                t.HasCheckConstraint(
                    "ck_industry_jobs_input_cost_non_negative", "input_cost_basis >= 0");
            });
        });

        modelBuilder.Entity<IndustryJobInput>(entity =>
        {
            entity.HasKey(e => new { e.IndustryJobId, e.ItemDefId, e.Style });

            entity.HasOne(e => e.IndustryJob)
                .WithMany(j => j.Inputs)
                .HasForeignKey(e => e.IndustryJobId);

            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_industry_job_inputs_quantity_positive", "quantity > 0");
                t.HasCheckConstraint(
                    "ck_industry_job_inputs_cost_non_negative", "cost_basis >= 0");
            });
        });
    }

    // ── Quests ───────────────────────────────────────────────────────────────

    private static void ConfigureQuests(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<QuestDef>(entity =>
        {
            entity.Property(e => e.Key).HasMaxLength(KeyLength);
            entity.Property(e => e.Name).HasMaxLength(NameLength);
            entity.Property(e => e.CareerKey).HasMaxLength(KeyLength);
            entity.HasIndex(e => e.Key).IsUnique();

            entity.HasOne(e => e.PrerequisiteQuestDef)
                .WithMany()
                .HasForeignKey(e => e.PrerequisiteQuestDefId);

            entity.HasOne(e => e.RewardSkill).WithMany().HasForeignKey(e => e.RewardSkillId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_quest_defs_reward_non_negative", "reward_credits >= 0");
                t.HasCheckConstraint("ck_quest_defs_xp_non_negative", "reward_xp >= 0");
                t.HasCheckConstraint(
                    "ck_quest_defs_cooldown_positive",
                    "cooldown_seconds IS NULL OR cooldown_seconds > 0");
            });
        });

        modelBuilder.Entity<QuestStep>(entity =>
        {
            entity.Property(e => e.Description).HasMaxLength(512);
            entity.Property(e => e.TargetKey).HasMaxLength(KeyLength);

            entity.HasOne(e => e.QuestDef)
                .WithMany(q => q.Steps)
                .HasForeignKey(e => e.QuestDefId);

            entity.HasIndex(e => new { e.QuestDefId, e.Ordinal }).IsUnique();

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_quest_steps_ordinal_positive", "ordinal > 0");
                t.HasCheckConstraint("ck_quest_steps_quantity_positive", "quantity > 0");
            });
        });

        modelBuilder.Entity<CharacterQuest>(entity =>
        {
            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);
            entity.HasOne(e => e.QuestDef).WithMany().HasForeignKey(e => e.QuestDefId);

            // Deliberately NOT unique: repeatable sidequests produce one row per completion,
            // and that history is what enforces the per-quest cooldown.
            entity.HasIndex(e => new { e.CharacterId, e.QuestDefId, e.State });

            entity.ToTable(t => t.HasCheckConstraint(
                "ck_character_quests_progress_non_negative",
                "step_ordinal > 0 AND step_progress >= 0"));
        });

        modelBuilder.Entity<Bounty>(entity =>
        {
            entity.HasOne(e => e.TargetCharacter).WithMany().HasForeignKey(e => e.TargetCharacterId);

            entity.HasIndex(e => e.TargetCharacterId).HasFilter("claimed_at IS NULL");
            entity.HasIndex(e => e.PosterCharacterId);

            entity.ToTable(t => t.HasCheckConstraint("ck_bounties_amount_positive", "amount > 0"));
        });
    }

    // ── Ledger, faucet, deaths ───────────────────────────────────────────────

    private static void ConfigureLedger(ModelBuilder modelBuilder)
    {
        modelBuilder.Entity<LedgerEntry>(entity =>
        {
            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);

            // Balance reconciliation: sum a character's deltas in time order.
            entity.HasIndex(e => new { e.CharacterId, e.CreatedAt });

            // EconSim's faucet and sink attribution is a GROUP BY over these two columns.
            entity.HasIndex(e => new { e.Reason, e.CreatedAt });
        });

        modelBuilder.Entity<CharacterFaucetDaily>(entity =>
        {
            entity.HasKey(e => new { e.CharacterId, e.UtcDate });

            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);

            // Named explicitly: EF would pluralise this to "character_faucet_dailies", which
            // is both ugly and not the name used in economy-design §2b.
            entity.ToTable("character_faucet_daily", t => t.HasCheckConstraint(
                "ck_character_faucet_daily_non_negative", "credits_granted >= 0"));
        });

        modelBuilder.Entity<AttackRecord>(entity =>
        {
            // One row a pair, in one direction: who last attacked whom, and when (ADR-0009).
            entity.HasIndex(e => new { e.AttackerCharacterId, e.TargetCharacterId }).IsUnique();

            entity.HasOne<Character>().WithMany().HasForeignKey(e => e.AttackerCharacterId);
            entity.HasOne<Character>().WithMany().HasForeignKey(e => e.TargetCharacterId);
        });

        modelBuilder.Entity<AppliedReport>(entity =>
        {
            // The game server's id is the key: a second insert of one id fails, whatever raced to it (ADR-0018).
            entity.Property(e => e.Id).ValueGeneratedNever();
            entity.Property(e => e.Kind).HasMaxLength(16);
        });

        modelBuilder.Entity<DeathRecord>(entity =>
        {
            entity.HasOne(e => e.Character).WithMany().HasForeignKey(e => e.CharacterId);

            entity.HasIndex(e => new { e.CharacterId, e.OccurredAt });
            entity.HasIndex(e => e.KillerCharacterId).HasFilter("killer_character_id IS NOT NULL");

            // A creature by key, not by row: kinds no longer authored are removed outright (ContentLoader), and a
            // death outlasts that. At most one of the two killers.
            entity.Property(e => e.KillerCreatureKey).HasMaxLength(64);
            entity.ToTable(t => t.HasCheckConstraint(
                "ck_death_records_one_killer", "killer_character_id IS NULL OR killer_creature_key IS NULL"));

            // What is still owed, found by the character it belongs to (task 103).
            entity.HasIndex(e => e.CharacterId)
                .HasDatabaseName("ix_death_records_costs_owed")
                .HasFilter("costs_applied_at IS NULL");
        });

        modelBuilder.Entity<DeathLoss>(entity =>
        {
            entity.HasKey(e => new { e.DeathRecordId, e.ItemDefId, e.Style });

            entity.HasOne(e => e.DeathRecord).WithMany().HasForeignKey(e => e.DeathRecordId);
            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_death_losses_dropped_non_negative", "dropped >= 0");
                t.HasCheckConstraint("ck_death_losses_destroyed_non_negative", "destroyed >= 0");
                t.HasCheckConstraint("ck_death_losses_something_lost", "dropped + destroyed > 0");
            });
        });

        modelBuilder.Entity<LootContainer>(entity =>
        {
            // One container a death: a second would be the dropped half twice.
            entity.HasOne(e => e.DeathRecord).WithMany().HasForeignKey(e => e.DeathRecordId);
            entity.HasIndex(e => e.DeathRecordId).IsUnique();

            entity.HasOne(e => e.DroppedByCharacter).WithMany().HasForeignKey(e => e.DroppedByCharacterId);
            entity.HasOne<StarSystem>().WithMany().HasForeignKey(e => e.StarSystemId);

            // The live ones are asked for by when they end.
            entity.HasIndex(e => e.ExpiresAt);

            entity.ToTable(t => t.HasCheckConstraint(
                "ck_loot_containers_expires_after_created", "expires_at > created_at"));
        });

        modelBuilder.Entity<LootContainerItem>(entity =>
        {
            entity.HasKey(e => new { e.LootContainerId, e.ItemDefId, e.Style });

            entity.HasOne(e => e.LootContainer).WithMany(c => c.Items).HasForeignKey(e => e.LootContainerId);
            entity.HasOne(e => e.ItemDef).WithMany().HasForeignKey(e => e.ItemDefId);

            entity.ToTable(t =>
            {
                t.HasCheckConstraint("ck_loot_container_items_quantity_positive", "quantity > 0");
                t.HasCheckConstraint("ck_loot_container_items_cost_non_negative", "cost_basis >= 0");
            });
        });
    }
}
