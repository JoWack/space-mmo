using Microsoft.EntityFrameworkCore.Migrations;
using Npgsql.EntityFrameworkCore.PostgreSQL.Metadata;

#nullable disable

namespace SpaceMMO.Data.Migrations
{
    /// <inheritdoc />
    public partial class WeaponTrees : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.CreateTable(
                name: "weapon_tree_nodes",
                columns: table => new
                {
                    id = table.Column<int>(type: "integer", nullable: false)
                        .Annotation("Npgsql:ValueGenerationStrategy", NpgsqlValueGenerationStrategy.IdentityByDefaultColumn),
                    skill_id = table.Column<int>(type: "integer", nullable: false),
                    key = table.Column<string>(type: "character varying(64)", maxLength: 64, nullable: false),
                    name = table.Column<string>(type: "character varying(128)", maxLength: 128, nullable: false),
                    tree_key = table.Column<string>(type: "character varying(64)", maxLength: 64, nullable: false),
                    tree_name = table.Column<string>(type: "character varying(128)", maxLength: 128, nullable: false),
                    kind = table.Column<string>(type: "character varying(48)", maxLength: 48, nullable: false),
                    upgrades = table.Column<string>(type: "character varying(64)", maxLength: 64, nullable: true),
                    effect = table.Column<string>(type: "text", nullable: false),
                    ordinal = table.Column<int>(type: "integer", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_weapon_tree_nodes", x => x.id);
                    table.ForeignKey(
                        name: "fk_weapon_tree_nodes_skills_skill_id",
                        column: x => x.skill_id,
                        principalTable: "skills",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                });

            migrationBuilder.CreateTable(
                name: "character_weapon_nodes",
                columns: table => new
                {
                    character_id = table.Column<int>(type: "integer", nullable: false),
                    weapon_tree_node_id = table.Column<int>(type: "integer", nullable: false),
                    skill_id = table.Column<int>(type: "integer", nullable: false),
                    equipped_slot = table.Column<int>(type: "integer", nullable: true)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_character_weapon_nodes", x => new { x.character_id, x.weapon_tree_node_id });
                    table.CheckConstraint("ck_character_weapon_nodes_slot", "equipped_slot BETWEEN 0 AND 2");
                    table.ForeignKey(
                        name: "fk_character_weapon_nodes_characters_character_id",
                        column: x => x.character_id,
                        principalTable: "characters",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                    table.ForeignKey(
                        name: "fk_character_weapon_nodes_skills_skill_id",
                        column: x => x.skill_id,
                        principalTable: "skills",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                    table.ForeignKey(
                        name: "fk_character_weapon_nodes_weapon_tree_nodes_weapon_tree_node_id",
                        column: x => x.weapon_tree_node_id,
                        principalTable: "weapon_tree_nodes",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                });

            migrationBuilder.CreateIndex(
                name: "ix_character_weapon_nodes_character_id_skill_id_equipped_slot",
                table: "character_weapon_nodes",
                columns: new[] { "character_id", "skill_id", "equipped_slot" },
                unique: true);

            migrationBuilder.CreateIndex(
                name: "ix_character_weapon_nodes_skill_id",
                table: "character_weapon_nodes",
                column: "skill_id");

            migrationBuilder.CreateIndex(
                name: "ix_character_weapon_nodes_weapon_tree_node_id",
                table: "character_weapon_nodes",
                column: "weapon_tree_node_id");

            migrationBuilder.CreateIndex(
                name: "ix_weapon_tree_nodes_skill_id_key",
                table: "weapon_tree_nodes",
                columns: new[] { "skill_id", "key" },
                unique: true);
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropTable(
                name: "character_weapon_nodes");

            migrationBuilder.DropTable(
                name: "weapon_tree_nodes");
        }
    }
}
