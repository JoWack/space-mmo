using Microsoft.EntityFrameworkCore.Migrations;

#nullable disable

namespace SpaceMMO.Data.Migrations
{
    /// <inheritdoc />
    public partial class WeaponHeat : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.AddColumn<int>(
                name: "weapon_heat_drain_delay_ms",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heat_drain_per_second",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heat_per_shot",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heat_restart_at",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heavy_charge_ms",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heavy_damage_percent",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heavy_heat",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_heavy_pierces",
                table: "item_defs",
                type: "integer",
                nullable: true);

            migrationBuilder.AddColumn<int>(
                name: "weapon_overheat_ms",
                table: "item_defs",
                type: "integer",
                nullable: true);
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropColumn(
                name: "weapon_heat_drain_delay_ms",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heat_drain_per_second",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heat_per_shot",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heat_restart_at",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heavy_charge_ms",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heavy_damage_percent",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heavy_heat",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_heavy_pierces",
                table: "item_defs");

            migrationBuilder.DropColumn(
                name: "weapon_overheat_ms",
                table: "item_defs");
        }
    }
}
