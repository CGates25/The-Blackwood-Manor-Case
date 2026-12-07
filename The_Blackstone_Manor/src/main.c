
#include <stdint.h>

/* =========================================================
   THE BLACKWOOD MANOR CASE
   Board: STM32 NUCLEO-L476RG
   Language: C with ARM Cortex-M4 inline Assembly
   Serial: USART2, 115200 baud
   ========================================================= */

/* ---------- STM32L476RG REGISTER ADDRESSES ---------- */

#define REG32(address) (*(volatile uint32_t *)(address))

#define RCC_AHB2ENR   REG32(0x4002104C)
#define RCC_APB1ENR1  REG32(0x40021058)

#define GPIOA_MODER   REG32(0x48000000)
#define GPIOA_AFRL    REG32(0x48000020)

#define USART2_CR1    REG32(0x40004400)
#define USART2_BRR    REG32(0x4000440C)
#define USART2_ISR    REG32(0x4000441C)
#define USART2_RDR    REG32(0x40004424)
#define USART2_TDR    REG32(0x40004428)

/* ---------- EVIDENCE FLAGS ---------- */

#define EV_NOTE       (1U << 0)
#define EV_LEDGER     (1U << 1)
#define EV_TEA        (1U << 2)
#define EV_FOOTPRINT  (1U << 3)
#define EV_TESTIMONY  (1U << 4)

/* ---------- ROOM NUMBERS ---------- */

#define ENTRANCE       0
#define STUDY          1
#define LIBRARY        2
#define KITCHEN        3
#define CONSERVATORY   4

/* ---------- PLAYER DATA ---------- */

typedef struct
{
    char name[24];
    uint8_t character;
    uint8_t difficulty;
    uint8_t room;
    uint8_t started;
    uint8_t won;

    uint32_t evidence;
    uint8_t puzzlesSolved;

} Player;

static Player player;

/* =========================================================
   ARM ASSEMBLY ROUTINE
   Counts the number of set bits in the evidence bitmask.
   ========================================================= */

uint32_t CountEvidenceAssembly(uint32_t value)
{
    uint32_t count;

    __asm volatile
    (
        "movs r1, #0       \n"
        "1:                \n"
        "cmp %0, #0        \n"
        "beq 2f            \n"
        "subs r2, %0, #1   \n"
        "ands %0, %0, r2   \n"
        "adds r1, r1, #1   \n"
        "b 1b              \n"
        "2:                \n"
        "mov %1, r1        \n"

        : "+r" (value), "=r" (count)
        :
        : "r1", "r2", "cc"
    );

    return count;
}

/* =========================================================
   UART COMMUNICATION
   USART2 uses PA2 (TX) and PA3 (RX).
   Default reset clock assumption: MSI at 4 MHz.
   ========================================================= */

void UART_Init(void)
{
    /* Enable GPIOA clock */
    RCC_AHB2ENR |= (1U << 0);

    /* Enable USART2 clock */
    RCC_APB1ENR1 |= (1U << 17);

    /* Configure PA2 and PA3 as alternate function */
    GPIOA_MODER &= ~(0xFU << 4);
    GPIOA_MODER |=  (0xAU << 4);

    /* Select alternate function 7 for PA2 and PA3 */
    GPIOA_AFRL &= ~(0xFFU << 8);
    GPIOA_AFRL |=  (0x77U << 8);

    /* Disable USART while configuring */
    USART2_CR1 = 0;

    /* 4 MHz / 115200 baud = approximately 35 */
    USART2_BRR = 35;

    /* Enable transmitter, receiver, and USART */
    USART2_CR1 = (1U << 0) | (1U << 2) | (1U << 3);
}

void UART_SendChar(char character)
{
    while (!(USART2_ISR & (1U << 7)))
    {
    }

    USART2_TDR = (uint8_t)character;
}

char UART_ReadChar(void)
{
    while (!(USART2_ISR & (1U << 5)))
    {
    }

    return (char)(USART2_RDR & 0xFFU);
}

void Print(const char *message)
{
    while (*message)
    {
        if (*message == '\n')
        {
            UART_SendChar('\r');
        }

        UART_SendChar(*message);
        message++;
    }
}

void ReadLine(char *buffer, uint32_t size)
{
    static uint8_t skipNextLF = 0;

    uint32_t index = 0;
    char input;

    if (size == 0)
        return;

    while (1)
    {
        input = UART_ReadChar();

        if (input == '\n' && skipNextLF)
        {
            skipNextLF = 0;
            continue;
        }

        if (input == '\r')
        {
            skipNextLF = 1;
            break;
        }

        if (input == '\n')
        {
            break;
        }

        if (input == '\b' || input == 127)
        {
            if (index > 0)
            {
                index--;
                Print("\b \b");
            }

            continue;
        }

        if (input >= 32 && input <= 126)
        {
            if (index < size - 1)
            {
                buffer[index++] = input;
                UART_SendChar(input);
            }
        }
    }

    buffer[index] = '\0';
    Print("\n");
}

int ToNumber(const char *text)
{
    int number = 0;
    int sign = 1;

    if (*text == '-')
    {
        sign = -1;
        text++;
    }

    if (*text == '\0')
        return -999;

    while (*text)
    {
        if (*text < '0' || *text > '9')
            return -999;

        number = number * 10 + (*text - '0');
        text++;
    }

    return number * sign;
}

uint8_t AskChoice(const char *prompt, uint8_t minimum,
                  uint8_t maximum)
{
    char input[12];
    int choice;

    while (1)
    {
        Print(prompt);
        ReadLine(input, sizeof(input));

        choice = ToNumber(input);

        if (choice >= minimum && choice <= maximum)
            return (uint8_t)choice;

        Print("Invalid choice. Try again.\n");
    }
}

uint8_t SameText(const char *a, const char *b)
{
    while (*a && *b)
    {
        if (*a != *b)
            return 0;

        a++;
        b++;
    }

    return (*a == '\0' && *b == '\0');
}

/* =========================================================
   GAME INFORMATION
   ========================================================= */

const char *RoomName(uint8_t room)
{
    switch (room)
    {
        case ENTRANCE: return "Entrance Hall";
        case STUDY: return "Study";
        case LIBRARY: return "Library";
        case KITCHEN: return "Kitchen";
        case CONSERVATORY: return "Conservatory";
        default: return "Unknown Room";
    }
}

uint8_t HasEvidenceInRoom(uint8_t room)
{
    switch (room)
    {
        case STUDY:
            return !(player.evidence & EV_NOTE);

        case LIBRARY:
            return !(player.evidence & EV_LEDGER);

        case KITCHEN:
            return !(player.evidence & EV_TEA);

        case CONSERVATORY:
            return !(player.evidence & EV_FOOTPRINT);

        default:
            return 0;
    }
}

/* =========================================================
   MAIN MENU
   ========================================================= */

void MainMenu(void)
{
    Print("\n");
    Print("========================================\n");
    Print("       THE BLACKWOOD MANOR CASE\n");
    Print("========================================\n");
    Print("          A Murder Mystery\n\n");

    Print("1. Start New Game\n");
    Print("2. Continue Game\n");
    Print("3. Quit\n");

    uint8_t choice = AskChoice("\nChoose: ", 1, 3);

    if (choice == 1)
    {
        player.started = 0;
        player.won = 0;
        player.evidence = 0;
        player.puzzlesSolved = 0;
        player.room = ENTRANCE;

        Print("\nWelcome, Detective.\n");
        Print("Lord Blackwood has been murdered.\n");
        Print("Your job is to discover the truth.\n\n");

        Print("Enter your detective name: ");
        ReadLine(player.name, sizeof(player.name));

        if (player.name[0] == '\0')
        {
            player.name[0] = 'D';
            player.name[1] = '\0';
        }

        Print("\nChoose your character:\n");
        Print("1. Detective - Experienced investigator\n");
        Print("2. Forensic Analyst - Skilled with physical clues\n");

        player.character = AskChoice("Choose: ", 1, 2);

        Print("\nChoose difficulty:\n");
        Print("1. Easy - Three attempts per puzzle, with hints\n");
        Print("2. Hard - One attempt per puzzle, no hints\n");

        player.difficulty = AskChoice("Choose: ", 1, 2);

        player.started = 1;

        Print("\nYour investigation begins...\n");
    }

    else if (choice == 2)
    {
        if (!player.started)
        {
            Print("\nThere is no game to continue.\n");
        }
        else
        {
            Print("\nReturning to your investigation...\n");
        }
    }

    else
    {
        Print("\nThank you for playing.\n");
        while (1)
        {
        }
    }
}

/* =========================================================
   MAP SYSTEM
   ========================================================= */

void ShowMap(void)
{
    Print("\n========== MANOR MAP ==========\n");

    Print("\nEAST WING\n");

    Print("Entrance Hall ");
    Print(player.room == ENTRANCE ? "[P]" : "   ");
    Print("\n");

    Print("      |\n");

    Print("Study ");
    Print(player.room == STUDY ? "[P]" : "   ");
    Print(HasEvidenceInRoom(STUDY) ? " *" : "");
    Print("\n      |\n");

    Print("Library ");
    Print(player.room == LIBRARY ? "[P]" : "   ");
    Print(HasEvidenceInRoom(LIBRARY) ? " *" : "");
    Print("\n");

    Print("\nWEST WING\n");

    Print("Kitchen ");
    Print(player.room == KITCHEN ? "[P]" : "   ");
    Print(HasEvidenceInRoom(KITCHEN) ? " *" : "");
    Print("\n      |\n");

    Print("Conservatory ");
    Print(player.room == CONSERVATORY ? "[P]" : "   ");
    Print(HasEvidenceInRoom(CONSERVATORY) ? " *" : "");
    Print("\n");

    Print("\n[P] = Your position\n");
    Print("[*] = Evidence still available\n");
    Print("===============================\n");
}

/* =========================================================
   ROOM MOVEMENT
   ========================================================= */

void MoveRoom(void)
{
    Print("\nWhere would you like to go?\n");

    Print("1. Entrance Hall\n");
    Print("2. Study\n");
    Print("3. Library\n");
    Print("4. Kitchen\n");
    Print("5. Conservatory\n");

    uint8_t choice = AskChoice("Travel to: ", 1, 5);

    player.room = choice - 1;

    Print("\nYou enter the ");
    Print(RoomName(player.room));
    Print(".\n");
}

/* =========================================================
   ROOM DESCRIPTIONS
   ========================================================= */

void ShowRoom(void)
{
    Print("\n================================\n");
    Print(RoomName(player.room));
    Print("\n================================\n");

    switch (player.room)
    {
        case ENTRANCE:
            Print("A grand staircase dominates the hall.\n");
            Print("A portrait of Lord Blackwood hangs above it.\n");
            Print("The manor feels unusually quiet.\n");
            break;

        case STUDY:
            Print("The room where Lord Blackwood was found.\n");
            Print("A desk sits beside a locked safe.\n");
            Print("A torn note lies near the fireplace.\n");
            break;

        case LIBRARY:
            Print("Tall shelves line the walls.\n");
            Print("An old financial ledger sits on a table.\n");
            Print("Dr. Vale often visited this room.\n");
            break;

        case KITCHEN:
            Print("A half-finished cup of tea sits on the counter.\n");
            Print("Arthur the butler worked here that evening.\n");
            break;

        case CONSERVATORY:
            Print("Rain taps against the glass windows.\n");
            Print("Muddy footprints cross the floor.\n");
            Print("They lead toward the garden entrance.\n");
            break;
    }
}

/* =========================================================
   ASCII OBJECT ART
   ========================================================= */

void ShowObject(uint8_t object)
{
    if (object == 1)
    {
        Print("\n      ___________\n");
        Print("     /           \\\n");
        Print("    |  TORN NOTE  |\n");
        Print("    |_____________|\n");
    }

    else if (object == 2)
    {
        Print("\n       _________\n");
        Print("      / LEDGER /|\n");
        Print("     /_______/ |\n");
        Print("     |       | /\n");
        Print("     |_______|/\n");
    }

    else if (object == 3)
    {
        Print("\n        (       )\n");
        Print("         )     (\n");
        Print("        (       )\n");
        Print("         |_____|\n");
        Print("         POISONED TEA\n");
    }

    else if (object == 4)
    {
        Print("\n       __    __\n");
        Print("      /  \\__/  \\\n");
        Print("      \\__/  \\__/\n");
        Print("       MUDDY PRINTS\n");
    }
}

/* =========================================================
   EVIDENCE INSPECTION
   ========================================================= */

void InspectRoom(void)
{
    Print("\nYou carefully search the room...\n");

    switch (player.room)
    {
        case STUDY:
            if (!(player.evidence & EV_NOTE))
            {
                ShowObject(1);
                Print("The note reads: 'The accounts must be hidden.'\n");
                Print("You collect the torn note.\n");
                player.evidence |= EV_NOTE;
            }
            else
            {
                Print("You already collected the torn note.\n");
            }
            break;

        case LIBRARY:
            if (!(player.evidence & EV_LEDGER))
            {
                ShowObject(2);
                Print("The ledger reveals unexplained payments.\n");
                Print("Several payments were made to Dr. Vale.\n");
                Print("You collect the financial ledger.\n");
                player.evidence |= EV_LEDGER;
            }
            else
            {
                Print("You already collected the ledger.\n");
            }
            break;

        case KITCHEN:
            if (!(player.evidence & EV_TEA))
            {
                ShowObject(3);
                Print("The tea contains traces of a strange substance.\n");
                Print("You collect the poisoned tea evidence.\n");
                player.evidence |= EV_TEA;
            }
            else
            {
                Print("You already collected the tea evidence.\n");
            }
            break;

        case CONSERVATORY:
            if (!(player.evidence & EV_FOOTPRINT))
            {
                ShowObject(4);
                Print("The muddy prints match a pair of expensive shoes.\n");
                Print("You collect the footprint evidence.\n");
                player.evidence |= EV_FOOTPRINT;
            }
            else
            {
                Print("You already collected the footprints.\n");
            }
            break;

        default:
            Print("You find nothing useful here.\n");
            break;
    }
}

/* =========================================================
   SUSPECT INTERROGATION
   ========================================================= */

void TalkToSuspect(void)
{
    Print("\nWho would you like to question?\n");
    Print("1. Evelyn Blackwood - Wife\n");
    Print("2. Dr. Vale - Business Partner\n");
    Print("3. Arthur - Butler\n");

    uint8_t choice = AskChoice("Choose suspect: ", 1, 3);

    if (choice == 1)
    {
        Print("\nEvelyn: I was in the conservatory that evening.\n");
        Print("I heard arguing coming from the study.\n");
    }

    else if (choice == 2)
    {
        Print("\nDr. Vale: I had nothing to do with his death.\n");
        Print("Our business disagreements were private.\n");
    }

    else
    {
        Print("\nArthur: I served Lord Blackwood his tea.\n");
        Print("Dr. Vale visited the study that evening.\n");

        if (!(player.evidence & EV_TESTIMONY))
        {
            Print("You record Arthur's testimony as evidence.\n");
            player.evidence |= EV_TESTIMONY;
        }
    }
}

/* =========================================================
   PUZZLE SYSTEM
   Three puzzles, each can only be solved once.
   ========================================================= */

void SolvePuzzle(void)
{
    char answer[24];
    const char *correctAnswer;
    const char *hint;
    uint8_t puzzleBit;

    if (player.room == STUDY)
    {
        correctAnswer = "1842";
        hint = "Hint: Think of the year Lord Blackwood inherited the manor.";
        puzzleBit = 1;
        Print("\nSTUDY PUZZLE\n");
        Print("The safe asks for a four-digit year.\n");
    }

    else if (player.room == LIBRARY)
    {
        correctAnswer = "27";
        hint = "Hint: Add the unexplained payments in the ledger.";
        puzzleBit = 2;
        Print("\nLIBRARY PUZZLE\n");
        Print("The ledger shows payments of 12, 8, and 7.\n");
        Print("What is their total?\n");
    }

    else if (player.room == KITCHEN)
    {
        correctAnswer = "3142";
        hint = "Hint: Follow the sequence 3, 1, 4, 2.";
        puzzleBit = 4;
        Print("\nKITCHEN PUZZLE\n");
        Print("Enter the missing sequence in order: 3, 1, 4, 2.\n");
    }

    else
    {
        Print("\nThere is no puzzle in this room.\n");
        return;
    }

    if (player.puzzlesSolved & puzzleBit)
    {
        Print("You already solved this puzzle.\n");
        return;
    }

    if (player.difficulty == 1)
    {
        Print(hint);
        Print("\nYou have three attempts.\n");
    }
    else
    {
        Print("Hard difficulty: one attempt. No hints.\n");
    }

    uint8_t attempts = (player.difficulty == 1) ? 3 : 1;

    while (attempts > 0)
    {
        Print("\nEnter answer: ");
        ReadLine(answer, sizeof(answer));

        if (SameText(answer, correctAnswer))
        {
            Print("\nCorrect! Puzzle solved.\n");
            player.puzzlesSolved |= puzzleBit;
            return;
        }

        attempts--;

        if (attempts > 0)
        {
            Print("Incorrect. Try again.\n");
        }
        else
        {
            Print("Incorrect. You have run out of attempts.\n");
        }
    }
}

/* =========================================================
   INVENTORY
   ========================================================= */

void ShowInventory(void)
{
    Print("\n========== CASE EVIDENCE ==========\n");

    if (player.evidence & EV_NOTE)
        Print("[X] Torn note\n");
    else
        Print("[ ] Torn note\n");

    if (player.evidence & EV_LEDGER)
        Print("[X] Financial ledger\n");
    else
        Print("[ ] Financial ledger\n");

    if (player.evidence & EV_TEA)
        Print("[X] Poisoned tea\n");
    else
        Print("[ ] Poisoned tea\n");

    if (player.evidence & EV_FOOTPRINT)
        Print("[X] Muddy footprints\n");
    else
        Print("[ ] Muddy footprints\n");

    if (player.evidence & EV_TESTIMONY)
        Print("[X] Arthur's testimony\n");
    else
        Print("[ ] Arthur's testimony\n");

    Print("\nEvidence collected: ");

    char number[4];
    uint32_t count = CountEvidenceAssembly(player.evidence);

    number[0] = (char)('0' + count);
    number[1] = '\0';

    Print(number);
    Print("/5\n");

    Print("Puzzles solved: ");

    number[0] = (char)('0' + CountEvidenceAssembly(player.puzzlesSolved));
    number[1] = '\0';

    Print(number);
    Print("/3\n");

    Print("===================================\n");
}

/* =========================================================
   ACCUSATION AND ENDING
   ========================================================= */

void MakeAccusation(void)
{
    Print("\nWho murdered Lord Blackwood?\n");
    Print("1. Evelyn Blackwood\n");
    Print("2. Dr. Vale\n");
    Print("3. Arthur the Butler\n");

    uint8_t choice = AskChoice("Your accusation: ", 1, 3);

    uint32_t evidenceCount = CountEvidenceAssembly(player.evidence);
    uint32_t puzzleCount = CountEvidenceAssembly(player.puzzlesSolved);

    if (choice != 2)
    {
        Print("\nYour accusation is incorrect.\n");
        Print("The real murderer remains free.\n");
        return;
    }

    if (evidenceCount < 4 || puzzleCount < 3)
    {
        Print("\nYou do not have enough evidence yet.\n");
        Print("Collect at least four pieces of evidence.\n");
        Print("Solve all three puzzles before accusing someone.\n");
        return;
    }

    Print("\n");
    Print("========================================\n");
    Print("          CASE CLOSED!\n");
    Print("========================================\n");

    Print("Dr. Vale is exposed as the murderer!\n");
    Print("The financial ledger revealed his motive.\n");
    Print("The poisoned tea connected him to the crime.\n");
    Print("Arthur's testimony placed him at the study.\n");

    Print("\nCongratulations, Detective ");
    Print(player.name);
    Print("!\n");

    Print("You solved THE BLACKWOOD MANOR CASE.\n");

    Print("\n              THE END\n");
    Print("========================================\n");

    player.won = 1;
}

/* =========================================================
   GAMEPLAY LOOP
   ========================================================= */

void GameLoop(void)
{
    uint8_t choice;

    while (player.started && !player.won)
    {
        ShowRoom();

        Print("\nWhat would you like to do?\n");
        Print("1. View Map\n");
        Print("2. Move to another room\n");
        Print("3. Inspect the room\n");
        Print("4. Talk to a suspect\n");
        Print("5. Solve a puzzle\n");
        Print("6. View evidence\n");
        Print("7. Make an accusation\n");
        Print("8. Return to main menu\n");

        choice = AskChoice("\nAction: ", 1, 8);

        switch (choice)
        {
            case 1:
                ShowMap();
                break;

            case 2:
                MoveRoom();
                break;

            case 3:
                InspectRoom();
                break;

            case 4:
                TalkToSuspect();
                break;

            case 5:
                SolvePuzzle();
                break;

            case 6:
                ShowInventory();
                break;

            case 7:
                MakeAccusation();
                break;

            case 8:
                return;
        }
    }
}

/* =========================================================
   MAIN PROGRAM
   ========================================================= */

int main(void)
{
    UART_Init();

    Print("\n\n");
    Print("***************************************\n");
    Print("       THE BLACKWOOD MANOR CASE\n");
    Print("***************************************\n");
    Print("STM32L476RG Detective Game\n");

    while (1)
    {
        MainMenu();

        if (player.started && !player.won)
        {
            GameLoop();
        }
    }
}
