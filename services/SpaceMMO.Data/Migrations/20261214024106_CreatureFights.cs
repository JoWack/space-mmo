using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace SpaceMMO.Data.Migrations
{
    /// <inheritdoc />
    public partial class CreatureFights : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<string>(
                name: "killer_creature_key",
                table: "death_records",
                type: "character varying(64)",
                maxLength: 64,
                nullable: true);

            migrationBuilder.AddColumn<string>(
                name: "attack_clip",
                table: "creature_kinds",
                type: "text",
                nullable: false,
                defaultValue: "");

            migrationBuilder.AddColumn<int>(
                name: "attack_damage",
                table: "creature_kinds",
                type: "integer",
                nullable: false,
                defaultValue: 0);

            migrationBuilder.AddColumn<double>(
                name: "attack_every_seconds",
                table: "creature_kinds",
                type: "double precision",
                nullable: false,
                defaultValue: 0.0);

            migrationBuilder.AddColumn<int>(
                name: "kill_xp",
                table: "creature_kinds",
                type: "integer",
                nullable: false,
                defaultValue: 0);

            migrationBuilder.AddCheckConstraint(
                name: "ck_death_records_one_killer",
                table: "death_records",
                sql: "killer_character_id IS NULL OR killer_creature_key IS NULL");

            // Kinds already seeded have no attack yet, and would fail the check below. Content is rewritten by every
            // seed, and --seed is what applies this migration, so these stand only until the same run's upsert.
            migrationBuilder.Sql(
                "UPDATE creature_kinds SET attack_clip = 'Idle', attack_damage = 1, attack_every_seconds = 1 "
                + "WHERE attack_damage = 0;");

            migrationBuilder.AddCheckConstraint(
                name: "ck_creature_kinds_attack",
                table: "creature_kinds",
                sql: "attack_damage > 0 AND attack_every_seconds > 0 AND attack_clip <> ''");

            migrationBuilder.AddCheckConstraint(
                name: "ck_creature_kinds_kill_xp_not_negative",
                table: "creature_kinds",
                sql: "kill_xp >= 0");
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropCheckConstraint(
                name: "ck_death_records_one_killer",
                table: "death_records");

            migrationBuilder.DropCheckConstraint(
                name: "ck_creature_kinds_attack",
                table: "creature_kinds");

            migrationBuilder.DropCheckConstraint(
                name: "ck_creature_kinds_kill_xp_not_negative",
                table: "creature_kinds");

            migrationBuilder.DropColumn(
                name: "killer_creature_key",
                table: "death_records");

            migrationBuilder.DropColumn(
                name: "attack_clip",
                table: "creature_kinds");

            migrationBuilder.DropColumn(
                name: "attack_damage",
                table: "creature_kinds");

            migrationBuilder.DropColumn(
                name: "attack_every_seconds",
                table: "creature_kinds");

            migrationBuilder.DropColumn(
                name: "kill_xp",
                table: "creature_kinds");
        }
    }
}
