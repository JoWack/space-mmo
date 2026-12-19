#include "SpaceMMOAbilityIcons.h"

#include "Fonts/FontMeasure.h"
#include "Framework/Application/SlateApplication.h"
#include "SpaceMMOBackendTypes.h"
#include "Styling/CoreStyle.h"

namespace
{
	/** What every icon is drawn in. */
	constexpr double IconCanvas = 48.0;

	struct FStroke
	{
		float Width;
		float Opacity;
		bool bFilled;
		bool bDashed;
		TArray<FVector2f> Points;
	};

	/** The mock's icons, their curves already cut into short lines. */
	const TMap<FName, TArray<FStroke>>& Drawn()
	{
		static const TMap<FName, TArray<FStroke>> All = []
		{
			TMap<FName, TArray<FStroke>> Icons;

			Icons.Add(TEXT("rifle")) = {
				{2.4f, 1.0f, false, false, {{4.0f, 22.0f}, {32.0f, 22.0f}, {38.0f, 19.0f}, {44.0f, 19.0f}, {44.0f, 24.0f},
					{32.0f, 24.0f}, {28.0f, 27.0f}, {28.0f, 33.0f}, {22.0f, 33.0f}, {21.0f, 28.0f}, {10.0f, 28.0f}, {8.0f, 32.0f},
					{4.0f, 32.0f}, {4.0f, 22.0f}}},
				{2.4f, 1.0f, false, false, {{14.0f, 22.0f}, {14.0f, 19.0f}, {24.0f, 19.0f}, {24.0f, 22.0f}}},
			};
			Icons.Add(TEXT("pistol")) = {
				{2.4f, 1.0f, false, false, {{8.0f, 16.0f}, {38.0f, 16.0f}, {38.0f, 23.0f}, {22.0f, 23.0f}, {20.0f, 25.0f},
					{20.0f, 34.0f}, {12.0f, 34.0f}, {14.0f, 23.0f}, {8.0f, 23.0f}, {8.0f, 16.0f}}},
				{2.4f, 1.0f, false, false, {{17.0f, 23.0f}, {17.0f, 27.0f}, {20.0f, 27.0f}}},
			};
			Icons.Add(TEXT("pinpoint")) = {
				{2.4f, 1.0f, false, false, {{37.0f, 24.0f}, {36.8f, 26.3f}, {36.2f, 28.4f}, {35.3f, 30.5f}, {34.0f, 32.4f},
					{32.4f, 34.0f}, {30.5f, 35.3f}, {28.4f, 36.2f}, {26.3f, 36.8f}, {24.0f, 37.0f}, {21.7f, 36.8f}, {19.6f, 36.2f},
					{17.5f, 35.3f}, {15.6f, 34.0f}, {14.0f, 32.4f}, {12.7f, 30.5f}, {11.8f, 28.4f}, {11.2f, 26.3f}, {11.0f, 24.0f},
					{11.2f, 21.7f}, {11.8f, 19.6f}, {12.7f, 17.5f}, {14.0f, 15.6f}, {15.6f, 14.0f}, {17.5f, 12.7f}, {19.6f, 11.8f},
					{21.7f, 11.2f}, {24.0f, 11.0f}, {26.3f, 11.2f}, {28.4f, 11.8f}, {30.5f, 12.7f}, {32.4f, 14.0f}, {34.0f, 15.6f},
					{35.3f, 17.5f}, {36.2f, 19.6f}, {36.8f, 21.7f}, {37.0f, 24.0f}}},
				{2.4f, 1.0f, true, false, {{27.0f, 24.0f}, {26.6f, 25.5f}, {25.5f, 26.6f}, {24.0f, 27.0f}, {22.5f, 26.6f},
					{21.4f, 25.5f}, {21.0f, 24.0f}, {21.4f, 22.5f}, {22.5f, 21.4f}, {24.0f, 21.0f}, {25.5f, 21.4f}, {26.6f, 22.5f},
					{27.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 4.0f}, {24.0f, 12.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 36.0f}, {24.0f, 44.0f}}},
				{2.4f, 1.0f, false, false, {{4.0f, 24.0f}, {12.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{36.0f, 24.0f}, {44.0f, 24.0f}}},
			};
			Icons.Add(TEXT("stance")) = {
				{2.4f, 1.0f, false, false, {{24.0f, 8.0f}, {24.0f, 22.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 22.0f}, {12.0f, 40.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 22.0f}, {36.0f, 40.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 22.0f}, {24.0f, 40.0f}}},
				{2.4f, 1.0f, false, false, {{14.0f, 10.0f}, {34.0f, 10.0f}}},
			};
			Icons.Add(TEXT("disruptor")) = {
				{2.4f, 1.0f, false, false, {{26.0f, 4.0f}, {12.0f, 27.0f}, {23.0f, 27.0f}, {20.0f, 44.0f}, {36.0f, 20.0f},
					{25.0f, 20.0f}, {26.0f, 4.0f}}},
				{2.4f, 1.0f, false, false, {{38.0f, 10.0f}, {42.0f, 7.0f}}},
				{2.4f, 1.0f, false, false, {{40.0f, 18.0f}, {45.0f, 18.0f}}},
				{2.4f, 1.0f, false, false, {{6.0f, 30.0f}, {2.0f, 30.0f}}},
				{2.4f, 1.0f, false, false, {{8.0f, 38.0f}, {4.0f, 41.0f}}},
			};
			Icons.Add(TEXT("sweep")) = {
				{2.4f, 1.0f, false, false, {{8.0f, 38.0f}, {11.4f, 35.1f}, {15.3f, 32.9f}, {19.6f, 31.6f}, {24.0f, 31.1f},
					{28.4f, 31.6f}, {32.7f, 32.9f}, {36.6f, 35.1f}, {40.0f, 38.0f}}},
				{2.4f, 0.6f, false, false, {{14.0f, 38.0f}, {16.1f, 36.2f}, {18.6f, 34.9f}, {21.2f, 34.1f}, {24.0f, 33.8f},
					{26.8f, 34.1f}, {29.4f, 34.9f}, {31.9f, 36.2f}, {34.0f, 38.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 40.0f}, {38.0f, 12.0f}}},
				{2.4f, 1.0f, true, false, {{26.5f, 40.0f}, {26.2f, 41.2f}, {25.2f, 42.2f}, {24.0f, 42.5f}, {22.8f, 42.2f},
					{21.8f, 41.2f}, {21.5f, 40.0f}, {21.8f, 38.8f}, {22.8f, 37.8f}, {24.0f, 37.5f}, {25.2f, 37.8f}, {26.2f, 38.8f},
					{26.5f, 40.0f}}},
			};
			Icons.Add(TEXT("vent")) = {
				{2.4f, 1.0f, false, false, {{30.0f, 24.0f}, {29.9f, 25.0f}, {29.6f, 26.1f}, {29.2f, 27.0f}, {28.6f, 27.9f},
					{27.9f, 28.6f}, {27.0f, 29.2f}, {26.1f, 29.6f}, {25.0f, 29.9f}, {24.0f, 30.0f}, {23.0f, 29.9f}, {21.9f, 29.6f},
					{21.0f, 29.2f}, {20.1f, 28.6f}, {19.4f, 27.9f}, {18.8f, 27.0f}, {18.4f, 26.1f}, {18.1f, 25.0f}, {18.0f, 24.0f},
					{18.1f, 23.0f}, {18.4f, 21.9f}, {18.8f, 21.0f}, {19.4f, 20.1f}, {20.1f, 19.4f}, {21.0f, 18.8f}, {21.9f, 18.4f},
					{23.0f, 18.1f}, {24.0f, 18.0f}, {25.0f, 18.1f}, {26.1f, 18.4f}, {27.0f, 18.8f}, {27.9f, 19.4f}, {28.6f, 20.1f},
					{29.2f, 21.0f}, {29.6f, 21.9f}, {29.9f, 23.0f}, {30.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 4.0f}, {24.0f, 12.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 36.0f}, {24.0f, 44.0f}}},
				{2.4f, 1.0f, false, false, {{4.0f, 24.0f}, {12.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{36.0f, 24.0f}, {44.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{10.0f, 10.0f}, {16.0f, 16.0f}}},
				{2.4f, 1.0f, false, false, {{32.0f, 32.0f}, {38.0f, 38.0f}}},
				{2.4f, 1.0f, false, false, {{38.0f, 10.0f}, {32.0f, 16.0f}}},
				{2.4f, 1.0f, false, false, {{10.0f, 38.0f}, {16.0f, 32.0f}}},
			};
			Icons.Add(TEXT("fire")) = {
				{2.4f, 1.0f, false, false, {{24.0f, 6.0f}, {25.1f, 8.8f}, {26.7f, 11.4f}, {28.7f, 13.9f}, {30.8f, 16.5f},
					{32.7f, 19.2f}, {34.4f, 22.3f}, {35.6f, 25.9f}, {36.0f, 30.0f}, {35.7f, 32.5f}, {35.0f, 34.9f}, {33.7f, 37.1f},
					{32.0f, 38.9f}, {30.0f, 40.4f}, {27.7f, 41.4f}, {25.3f, 41.9f}, {22.7f, 41.9f}, {20.3f, 41.4f}, {18.0f, 40.4f},
					{16.0f, 38.9f}, {14.3f, 37.1f}, {13.0f, 34.9f}, {12.3f, 32.5f}, {12.0f, 30.0f}, {12.2f, 27.9f}, {12.6f, 26.0f},
					{13.3f, 24.3f}, {14.1f, 22.6f}, {15.0f, 21.0f}, {15.8f, 19.5f}, {16.5f, 17.8f}, {17.0f, 16.0f}, {17.8f, 17.4f},
					{18.5f, 18.5f}, {19.2f, 19.3f}, {20.0f, 20.0f}, {20.8f, 20.5f}, {21.5f, 20.8f}, {22.2f, 20.9f}, {23.0f, 21.0f},
					{22.7f, 19.1f}, {22.6f, 17.2f}, {22.6f, 15.4f}, {22.8f, 13.5f}, {23.0f, 11.6f}, {23.3f, 9.8f}, {23.6f, 7.9f},
					{24.0f, 6.0f}, {24.0f, 6.0f}}},
			};
			Icons.Add(TEXT("up")) = {
				{2.8f, 1.0f, false, false, {{14.0f, 28.0f}, {24.0f, 18.0f}, {34.0f, 28.0f}}},
			};
			Icons.Add(TEXT("eye")) = {
				{2.4f, 1.0f, false, false, {{4.0f, 24.0f}, {4.4f, 23.5f}, {5.4f, 22.1f}, {7.2f, 20.2f}, {9.5f, 18.0f},
					{12.4f, 15.8f}, {15.8f, 13.9f}, {19.7f, 12.5f}, {24.0f, 12.0f}, {28.3f, 12.5f}, {32.2f, 13.9f}, {35.6f, 15.8f},
					{38.5f, 18.0f}, {40.8f, 20.2f}, {42.6f, 22.1f}, {43.6f, 23.5f}, {44.0f, 24.0f}, {43.6f, 24.5f}, {42.6f, 25.9f},
					{40.8f, 27.8f}, {38.5f, 30.0f}, {35.6f, 32.2f}, {32.2f, 34.1f}, {28.3f, 35.5f}, {24.0f, 36.0f}, {19.7f, 35.5f},
					{15.8f, 34.1f}, {12.4f, 32.2f}, {9.5f, 30.0f}, {7.2f, 27.8f}, {5.4f, 25.9f}, {4.4f, 24.5f}, {4.0f, 24.0f},
					{4.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{29.0f, 24.0f}, {28.9f, 24.9f}, {28.7f, 25.7f}, {28.3f, 26.5f}, {27.8f, 27.2f},
					{27.2f, 27.8f}, {26.5f, 28.3f}, {25.7f, 28.7f}, {24.9f, 28.9f}, {24.0f, 29.0f}, {23.1f, 28.9f}, {22.3f, 28.7f},
					{21.5f, 28.3f}, {20.8f, 27.8f}, {20.2f, 27.2f}, {19.7f, 26.5f}, {19.3f, 25.7f}, {19.1f, 24.9f}, {19.0f, 24.0f},
					{19.1f, 23.1f}, {19.3f, 22.3f}, {19.7f, 21.5f}, {20.2f, 20.8f}, {20.8f, 20.2f}, {21.5f, 19.7f}, {22.3f, 19.3f},
					{23.1f, 19.1f}, {24.0f, 19.0f}, {24.9f, 19.1f}, {25.7f, 19.3f}, {26.5f, 19.7f}, {27.2f, 20.2f}, {27.8f, 20.8f},
					{28.3f, 21.5f}, {28.7f, 22.3f}, {28.9f, 23.1f}, {29.0f, 24.0f}}},
			};
			Icons.Add(TEXT("head")) = {
				{2.4f, 1.0f, false, false, {{33.0f, 18.0f}, {32.9f, 19.6f}, {32.5f, 21.1f}, {31.8f, 22.5f}, {30.9f, 23.8f},
					{29.8f, 24.9f}, {28.5f, 25.8f}, {27.1f, 26.5f}, {25.6f, 26.9f}, {24.0f, 27.0f}, {22.4f, 26.9f}, {20.9f, 26.5f},
					{19.5f, 25.8f}, {18.2f, 24.9f}, {17.1f, 23.8f}, {16.2f, 22.5f}, {15.5f, 21.1f}, {15.1f, 19.6f}, {15.0f, 18.0f},
					{15.1f, 16.4f}, {15.5f, 14.9f}, {16.2f, 13.5f}, {17.1f, 12.2f}, {18.2f, 11.1f}, {19.5f, 10.2f}, {20.9f, 9.5f},
					{22.4f, 9.1f}, {24.0f, 9.0f}, {25.6f, 9.1f}, {27.1f, 9.5f}, {28.5f, 10.2f}, {29.8f, 11.1f}, {30.9f, 12.2f},
					{31.8f, 13.5f}, {32.5f, 14.9f}, {32.9f, 16.4f}, {33.0f, 18.0f}}},
				{2.4f, 1.0f, false, false, {{10.0f, 42.0f}, {10.9f, 39.2f}, {12.2f, 36.8f}, {13.7f, 34.7f}, {15.5f, 33.0f},
					{17.5f, 31.7f}, {19.6f, 30.8f}, {21.8f, 30.2f}, {24.0f, 30.0f}, {26.2f, 30.2f}, {28.4f, 30.8f}, {30.5f, 31.7f},
					{32.5f, 33.0f}, {34.3f, 34.7f}, {35.8f, 36.8f}, {37.1f, 39.2f}, {38.0f, 42.0f}}},
				{1.6f, 1.0f, false, false, {{18.0f, 18.0f}, {30.0f, 18.0f}}},
				{1.6f, 1.0f, false, false, {{24.0f, 12.0f}, {24.0f, 24.0f}}},
			};
			Icons.Add(TEXT("snow")) = {
				{2.4f, 1.0f, false, false, {{24.0f, 4.0f}, {24.0f, 44.0f}}},
				{2.4f, 1.0f, false, false, {{7.0f, 14.0f}, {41.0f, 34.0f}}},
				{2.4f, 1.0f, false, false, {{41.0f, 14.0f}, {7.0f, 34.0f}}},
			};
			Icons.Add(TEXT("clock")) = {
				{2.4f, 1.0f, false, false, {{41.0f, 24.0f}, {40.7f, 27.0f}, {40.0f, 29.8f}, {38.7f, 32.5f}, {37.0f, 34.9f},
					{34.9f, 37.0f}, {32.5f, 38.7f}, {29.8f, 40.0f}, {27.0f, 40.7f}, {24.0f, 41.0f}, {21.0f, 40.7f}, {18.2f, 40.0f},
					{15.5f, 38.7f}, {13.1f, 37.0f}, {11.0f, 34.9f}, {9.3f, 32.5f}, {8.0f, 29.8f}, {7.3f, 27.0f}, {7.0f, 24.0f},
					{7.3f, 21.0f}, {8.0f, 18.2f}, {9.3f, 15.5f}, {11.0f, 13.1f}, {13.1f, 11.0f}, {15.5f, 9.3f}, {18.2f, 8.0f},
					{21.0f, 7.3f}, {24.0f, 7.0f}, {27.0f, 7.3f}, {29.8f, 8.0f}, {32.5f, 9.3f}, {34.9f, 11.0f}, {37.0f, 13.1f},
					{38.7f, 15.5f}, {40.0f, 18.2f}, {40.7f, 21.0f}, {41.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 13.0f}, {24.0f, 24.0f}, {31.0f, 29.0f}}},
			};
			Icons.Add(TEXT("skull")) = {
				{2.4f, 1.0f, false, false, {{10.0f, 22.0f}, {10.3f, 19.1f}, {11.2f, 16.3f}, {12.7f, 13.8f}, {14.6f, 11.6f},
					{17.0f, 9.9f}, {19.7f, 8.7f}, {22.5f, 8.1f}, {25.5f, 8.1f}, {28.3f, 8.7f}, {31.0f, 9.9f}, {33.4f, 11.6f},
					{35.3f, 13.8f}, {36.8f, 16.3f}, {37.7f, 19.1f}, {38.0f, 22.0f}, {38.0f, 30.0f}, {34.0f, 32.0f}, {34.0f, 38.0f},
					{14.0f, 38.0f}, {14.0f, 32.0f}, {10.0f, 30.0f}, {10.0f, 22.0f}}},
				{2.4f, 1.0f, false, false, {{21.0f, 24.0f}, {20.6f, 25.5f}, {19.5f, 26.6f}, {18.0f, 27.0f}, {16.5f, 26.6f},
					{15.4f, 25.5f}, {15.0f, 24.0f}, {15.4f, 22.5f}, {16.5f, 21.4f}, {18.0f, 21.0f}, {19.5f, 21.4f}, {20.6f, 22.5f},
					{21.0f, 24.0f}}},
				{2.4f, 1.0f, false, false, {{33.0f, 24.0f}, {32.6f, 25.5f}, {31.5f, 26.6f}, {30.0f, 27.0f}, {28.5f, 26.6f},
					{27.4f, 25.5f}, {27.0f, 24.0f}, {27.4f, 22.5f}, {28.5f, 21.4f}, {30.0f, 21.0f}, {31.5f, 21.4f}, {32.6f, 22.5f},
					{33.0f, 24.0f}}},
			};
			Icons.Add(TEXT("gauge")) = {
				{2.4f, 1.0f, false, false, {{8.0f, 34.0f}, {8.3f, 30.7f}, {9.4f, 27.5f}, {11.1f, 24.6f}, {13.3f, 22.1f},
					{16.0f, 20.1f}, {19.1f, 18.8f}, {22.3f, 18.1f}, {25.7f, 18.1f}, {28.9f, 18.8f}, {32.0f, 20.1f}, {34.7f, 22.1f},
					{36.9f, 24.6f}, {38.6f, 27.5f}, {39.7f, 30.7f}, {40.0f, 34.0f}}},
				{2.4f, 1.0f, false, false, {{24.0f, 34.0f}, {33.0f, 23.0f}}},
			};
			Icons.Add(TEXT("shield")) = {
				{2.4f, 1.0f, false, false, {{24.0f, 4.0f}, {40.0f, 10.0f}, {40.0f, 22.0f}, {39.7f, 25.7f}, {38.8f, 29.1f},
					{37.3f, 32.3f}, {35.4f, 35.2f}, {33.0f, 37.9f}, {30.3f, 40.3f}, {27.3f, 42.3f}, {24.0f, 44.0f}, {20.7f, 42.3f},
					{17.7f, 40.3f}, {15.0f, 37.9f}, {12.6f, 35.2f}, {10.7f, 32.3f}, {9.2f, 29.1f}, {8.3f, 25.7f}, {8.0f, 22.0f},
					{8.0f, 10.0f}, {24.0f, 4.0f}}},
			};
			Icons.Add(TEXT("core")) = {
				{2.4f, 1.0f, false, false, {{32.0f, 24.0f}, {31.9f, 25.4f}, {31.5f, 26.7f}, {30.9f, 28.0f}, {30.1f, 29.1f},
					{29.1f, 30.1f}, {28.0f, 30.9f}, {26.7f, 31.5f}, {25.4f, 31.9f}, {24.0f, 32.0f}, {22.6f, 31.9f}, {21.3f, 31.5f},
					{20.0f, 30.9f}, {18.9f, 30.1f}, {17.9f, 29.1f}, {17.1f, 28.0f}, {16.5f, 26.7f}, {16.1f, 25.4f}, {16.0f, 24.0f},
					{16.1f, 22.6f}, {16.5f, 21.3f}, {17.1f, 20.0f}, {17.9f, 18.9f}, {18.9f, 17.9f}, {20.0f, 17.1f}, {21.3f, 16.5f},
					{22.6f, 16.1f}, {24.0f, 16.0f}, {25.4f, 16.1f}, {26.7f, 16.5f}, {28.0f, 17.1f}, {29.1f, 17.9f}, {30.1f, 18.9f},
					{30.9f, 20.0f}, {31.5f, 21.3f}, {31.9f, 22.6f}, {32.0f, 24.0f}}},
				{2.4f, 1.0f, false, true, {{40.0f, 24.0f}, {39.8f, 26.8f}, {39.0f, 29.5f}, {37.9f, 32.0f}, {36.3f, 34.3f},
					{34.3f, 36.3f}, {32.0f, 37.9f}, {29.5f, 39.0f}, {26.8f, 39.8f}, {24.0f, 40.0f}, {21.2f, 39.8f}, {18.5f, 39.0f},
					{16.0f, 37.9f}, {13.7f, 36.3f}, {11.7f, 34.3f}, {10.1f, 32.0f}, {9.0f, 29.5f}, {8.2f, 26.8f}, {8.0f, 24.0f},
					{8.2f, 21.2f}, {9.0f, 18.5f}, {10.1f, 16.0f}, {11.7f, 13.7f}, {13.7f, 11.7f}, {16.0f, 10.1f}, {18.5f, 9.0f},
					{21.2f, 8.2f}, {24.0f, 8.0f}, {26.8f, 8.2f}, {29.5f, 9.0f}, {32.0f, 10.1f}, {34.3f, 11.7f}, {36.3f, 13.7f},
					{37.9f, 16.0f}, {39.0f, 18.5f}, {39.8f, 21.2f}, {40.0f, 24.0f}}},
			};
			return Icons;
		}();

		return All;
	}
}

void SpaceMMO::Painting::Fill(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry,
	const TArray<FVector2D>& Corners, const FLinearColor& Colour)
{
	if (Corners.Num() < 3)
	{
		return;
	}

	const FSlateResourceHandle White =
		FSlateApplication::Get().GetRenderer()->GetResourceHandle(*FCoreStyle::Get().GetBrush("WhiteBrush"));

	TArray<FSlateVertex> Vertices;
	TArray<SlateIndex> Indices;

	for (const FVector2D& Corner : Corners)
	{
		Vertices.Add(FSlateVertex::Make<ESlateVertexRounding::Disabled>(
			Geometry.GetAccumulatedRenderTransform(), FVector2f(Corner), FVector2f(0.5f, 0.5f), Colour.ToFColor(true)));
	}

	for (int32 Index = 1; Index + 1 < Corners.Num(); ++Index)
	{
		Indices.Append({0, static_cast<SlateIndex>(Index), static_cast<SlateIndex>(Index + 1)});
	}

	FSlateDrawElement::MakeCustomVerts(Elements, Layer, White, Vertices, Indices, nullptr, 0, 0);
}

void SpaceMMO::Painting::Box(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry, const FVector2D& At,
	const FVector2D& Size, const FSlateBrush& Brush)
{
	FSlateDrawElement::MakeBox(Elements, Layer, Geometry.ToPaintGeometry(Size, FSlateLayoutTransform(FVector2f(At))), &Brush,
		ESlateDrawEffect::None, Brush.GetTint(FWidgetStyle()));
}

void SpaceMMO::Painting::Words(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry, const FVector2D& Middle,
	const FString& Text, const FSlateFontInfo& Font, const FLinearColor& Colour)
{
	const FVector2D Extent = FSlateApplication::Get().GetRenderer()->GetFontMeasureService()->Measure(Text, Font);

	FSlateDrawElement::MakeText(Elements, Layer,
		Geometry.ToPaintGeometry(Extent, FSlateLayoutTransform(FVector2f(Middle - Extent * 0.5))), Text, Font, ESlateDrawEffect::None, Colour);
}

TArray<FVector2D> SpaceMMO::Painting::Circle(const FVector2D& Centre, const double Radius)
{
	constexpr int32 Sides = 48;

	TArray<FVector2D> Points;

	for (int32 Side = 0; Side <= Sides; ++Side)
	{
		const double Angle = 2.0 * PI * Side / Sides;
		Points.Add(Centre + FVector2D(FMath::Cos(Angle), FMath::Sin(Angle)) * Radius);
	}

	return Points;
}

FName SpaceMMO::AbilityIcons::ForAbility(const FString& NodeKey)
{
	static const TMap<FString, FName> ByKey = {
		{TEXT("pinpoint"), TEXT("pinpoint")},
		{TEXT("steady_stance"), TEXT("stance")},
		{TEXT("disruptor_bolt"), TEXT("disruptor")},
		{TEXT("long_sight"), TEXT("eye")},
		{TEXT("weak_point"), TEXT("head")},
		{TEXT("cold_barrel"), TEXT("snow")},
		{TEXT("patience"), TEXT("clock")},
		{TEXT("killshot"), TEXT("skull")},
		{TEXT("sweep"), TEXT("sweep")},
		{TEXT("vent"), TEXT("vent")},
		{TEXT("incendiary_shot"), TEXT("fire")},
		{TEXT("scorch"), TEXT("fire")},
		{TEXT("running_hot"), TEXT("gauge")},
		{TEXT("heat_sink"), TEXT("core")},
		{TEXT("thermal_shield"), TEXT("shield")},
		{TEXT("meltdown"), TEXT("core")},
	};

	const FName* const Found = ByKey.Find(NodeKey);

	return Found != nullptr ? *Found : NAME_None;
}

FName SpaceMMO::AbilityIcons::ForNode(const FBackendWeaponNode& Node)
{
	return Node.Kind == EBackendWeaponNodeKind::Upgrade ? FName(TEXT("up")) : ForAbility(Node.Key);
}

FName SpaceMMO::AbilityIcons::ForWeapon(const FString& Key)
{
	return Key.IsEmpty() ? NAME_None : Key.Contains(TEXT("pistol")) ? FName(TEXT("pistol")) : FName(TEXT("rifle"));
}

bool SpaceMMO::AbilityIcons::IsDrawn(const FName Icon)
{
	return Drawn().Contains(Icon);
}

void SpaceMMO::AbilityIcons::Paint(FSlateWindowElementList& Elements, const int32 Layer, const FGeometry& Geometry, const FVector2D& At,
	const double Size, const FName Icon, const FLinearColor& Colour)
{
	const TArray<FStroke>* const Strokes = Drawn().Find(Icon);

	if (Strokes == nullptr)
	{
		return;
	}

	const double Scale = Size / IconCanvas;

	for (const FStroke& Stroke : *Strokes)
	{
		const FLinearColor Ink = Colour.CopyWithNewOpacity(Colour.A * Stroke.Opacity);

		TArray<FVector2D> Points;

		for (const FVector2f& Point : Stroke.Points)
		{
			Points.Add(At + FVector2D(Point) * Scale);
		}

		if (Stroke.bFilled)
		{
			Painting::Fill(Elements, Layer, Geometry, Points, Ink);
		}

		const float Thickness = static_cast<float>(Stroke.Width * Scale);

		if (Stroke.bDashed)
		{
			TArray<FVector2f> Narrow;

			for (const FVector2D& Point : Points)
			{
				Narrow.Add(FVector2f(Point));
			}

			FSlateDrawElement::MakeDashedLines(Elements, Layer, Geometry.ToPaintGeometry(), MoveTemp(Narrow), ESlateDrawEffect::None,
				Ink, Thickness, static_cast<float>(4.0 * Scale * Geometry.Scale));
		}
		else
		{
			FSlateDrawElement::MakeLines(
				Elements, Layer, Geometry.ToPaintGeometry(), Points, ESlateDrawEffect::None, Ink, true, Thickness);
		}
	}
}
