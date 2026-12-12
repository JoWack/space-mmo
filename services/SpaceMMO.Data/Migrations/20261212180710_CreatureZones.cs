using Microsoft.EntityFrameworkCore.Migrations;
using Npgsql.EntityFrameworkCore.PostgreSQL.Metadata;

#nullable disable

namespace SpaceMMO.Data.Migrations
{
    /// <inheritdoc />
    public partial class CreatureZones : Migration
    {
        /// <inheritdoc />
        protected override void Up(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.CreateTable(
                name: "creature_kinds",
                columns: table => new
                {
                    id = table.Column<int>(type: "integer", nullable: false)
                        .Annotation("Npgsql:ValueGenerationStrategy", NpgsqlValueGenerationStrategy.IdentityByDefaultColumn),
                    key = table.Column<string>(type: "text", nullable: false),
                    name = table.Column<string>(type: "text", nullable: false),
                    asset = table.Column<string>(type: "text", nullable: false),
                    temper = table.Column<string>(type: "character varying(48)", maxLength: 48, nullable: false),
                    health = table.Column<int>(type: "integer", nullable: false),
                    walk_metres_per_second = table.Column<double>(type: "double precision", nullable: false),
                    run_metres_per_second = table.Column<double>(type: "double precision", nullable: false),
                    notice_metres = table.Column<double>(type: "double precision", nullable: false),
                    chase_metres = table.Column<double>(type: "double precision", nullable: false),
                    respawn_seconds = table.Column<int>(type: "integer", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_creature_kinds", x => x.id);
                    table.CheckConstraint("ck_creature_kinds_chase_not_negative", "chase_metres >= 0");
                    table.CheckConstraint("ck_creature_kinds_health_positive", "health > 0");
                    table.CheckConstraint("ck_creature_kinds_notice_positive", "notice_metres > 0");
                    table.CheckConstraint("ck_creature_kinds_respawn_positive", "respawn_seconds > 0");
                    table.CheckConstraint("ck_creature_kinds_speeds", "walk_metres_per_second > 0 AND run_metres_per_second >= walk_metres_per_second");
                });

            migrationBuilder.CreateTable(
                name: "creature_zones",
                columns: table => new
                {
                    id = table.Column<int>(type: "integer", nullable: false)
                        .Annotation("Npgsql:ValueGenerationStrategy", NpgsqlValueGenerationStrategy.IdentityByDefaultColumn),
                    key = table.Column<string>(type: "text", nullable: false),
                    body_id = table.Column<int>(type: "integer", nullable: false),
                    creature_kind_id = table.Column<int>(type: "integer", nullable: false),
                    count = table.Column<int>(type: "integer", nullable: false),
                    radius_metres = table.Column<double>(type: "double precision", nullable: false),
                    direction_x = table.Column<double>(type: "double precision", nullable: false),
                    direction_y = table.Column<double>(type: "double precision", nullable: false),
                    direction_z = table.Column<double>(type: "double precision", nullable: false)
                },
                constraints: table =>
                {
                    table.PrimaryKey("pk_creature_zones", x => x.id);
                    table.CheckConstraint("ck_creature_zones_count_in_range", "count BETWEEN 1 AND 20");
                    table.CheckConstraint("ck_creature_zones_direction_nonzero", "direction_x <> 0 OR direction_y <> 0 OR direction_z <> 0");
                    table.CheckConstraint("ck_creature_zones_radius_positive", "radius_metres > 0");
                    table.ForeignKey(
                        name: "fk_creature_zones_bodies_body_id",
                        column: x => x.body_id,
                        principalTable: "bodies",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                    table.ForeignKey(
                        name: "fk_creature_zones_creature_kinds_creature_kind_id",
                        column: x => x.creature_kind_id,
                        principalTable: "creature_kinds",
                        principalColumn: "id",
                        onDelete: ReferentialAction.Restrict);
                });

            migrationBuilder.CreateIndex(
                name: "ix_creature_kinds_key",
                table: "creature_kinds",
                column: "key",
                unique: true);

            migrationBuilder.CreateIndex(
                name: "ix_creature_zones_body_id",
                table: "creature_zones",
                column: "body_id");

            migrationBuilder.CreateIndex(
                name: "ix_creature_zones_creature_kind_id",
                table: "creature_zones",
                column: "creature_kind_id");

            migrationBuilder.CreateIndex(
                name: "ix_creature_zones_key",
                table: "creature_zones",
                column: "key",
                unique: true);
        }

        /// <inheritdoc />
        protected override void Down(MigrationBuilder migrationBuilder)
        {
            migrationBuilder.DropTable(
                name: "creature_zones");

            migrationBuilder.DropTable(
                name: "creature_kinds");
        }
    }
}
