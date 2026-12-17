/* Email Inbox Management System - standard C99 (Code::Blocks / GCC / MinGW)
 * Files: users.dat, emails.dat, folders.dat (created in the working directory)
 *
 * Design: every email is stored as TWO independent records:
 *   - an INBOX copy owned by the recipient
 *   - a SENT copy owned by the sender
 * Each record has its own unique ID, so deleting, starring or moving a
 * message only affects the selected user's own copy.
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ctype.h>
#include <time.h>

#define MAX_USERS   100
#define MAX_EMAILS  2000
#define MAX_FOLDERS 200

#define ULEN 21     /* username buffer (20 chars + NUL)  */
#define FLEN 21     /* folder name buffer                */
#define SLEN 101    /* subject buffer                    */
#define BLEN 1001   /* body buffer                       */
#define DLEN 20     /* date string "YYYY-MM-DD HH:MM"    */

#define USERS_FILE   "users.dat"
#define EMAILS_FILE  "emails.dat"
#define FOLDERS_FILE "folders.dat"

enum { BOX_INBOX = 0, BOX_SENT = 1 };
enum { V_INBOX, V_SENT, V_FOLDER, V_STARRED, V_SEARCH };
enum { S_SENDER = 1, S_SUBJECT = 2, S_WORD = 3 };

typedef struct {
    char username[ULEN];
    unsigned long pwHash;
} User;

typedef struct {
    int  id;
    char owner[ULEN];
    int  box;
    char sender[ULEN];
    char recipient[ULEN];
    char subject[SLEN];
    char body[BLEN];
    char folder[FLEN];      /* empty string = default Inbox/Sent */
    char date[DLEN];
    int  isRead;
    int  starred;
} Email;

typedef struct {
    char owner[ULEN];
    char name[FLEN];
} Folder;

static User   users[MAX_USERS];
static int    userCount = 0;
static Email  emails[MAX_EMAILS];
static int    emailCount = 0;
static int    nextId = 1;
static Folder folders[MAX_FOLDERS];
static int    folderCount = 0;

/* ------------------------------------------------------------------ */
/* Input helpers                                                       */
/* ------------------------------------------------------------------ */
static void trim(char *s)
{
    size_t len, start = 0;
    len = strlen(s);
    while (len > 0 && isspace((unsigned char)s[len - 1])) s[--len] = '\0';
    while (s[start] && isspace((unsigned char)s[start])) start++;
    if (start > 0) memmove(s, s + start, strlen(s + start) + 1);
}

/* Reads one line safely; exits cleanly on end-of-input (no infinite loops). */
static void readLine(const char *prompt, char *buf, size_t size)
{
    printf("%s", prompt);
    fflush(stdout);
    if (fgets(buf, (int)size, stdin) == NULL) {
        printf("\nInput closed. Exiting.\n");
        exit(0);
    }
    if (strchr(buf, '\n') == NULL) {            /* line longer than buffer: discard rest */
        int c;
        while ((c = getchar()) != '\n' && c != EOF) { }
    }
    trim(buf);
}

static int readInt(const char *prompt, int lo, int hi)
{
    char buf[64], *end;
    long v;
    for (;;) {
        readLine(prompt, buf, sizeof buf);
        if (buf[0] == '\0') { printf("Please enter a number.\n"); continue; }
        v = strtol(buf, &end, 10);
        if (*end != '\0') { printf("Invalid input. Enter a number.\n"); continue; }
        if (v < lo || v > hi) { printf("Enter a number between %d and %d.\n", lo, hi); continue; }
        return (int)v;
    }
}

static void readBody(char *body, size_t size)
{
    char line[256];
    size_t len = 0;
    int full = 0;
    body[0] = '\0';
    printf("Enter message. Finish with a line containing only a dot (.)\n");
    for (;;) {
        if (fgets(line, sizeof line, stdin) == NULL) break;
        if (strchr(line, '\n') == NULL) {       /* overlong line: drop the remainder */
            int c;
            while ((c = getchar()) != '\n' && c != EOF) { }
        }
        {
            size_t l = strlen(line);
            while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r')) line[--l] = '\0';
        }
        if (strcmp(line, ".") == 0) break;
        if (full) continue;                     /* keep consuming until the dot */
        if (len + strlen(line) + 2 > size) {
            printf("Message size limit reached; remaining text is ignored.\n");
            full = 1;
            continue;
        }
        strcpy(body + len, line);
        len += strlen(line);
        body[len++] = '\n';
        body[len] = '\0';
    }
}

static void toLowerStr(char *s)
{
    for (; *s; s++) *s = (char)tolower((unsigned char)*s);
}

static int eqCI(const char *a, const char *b)
{
    while (*a && *b) {
        if (tolower((unsigned char)*a) != tolower((unsigned char)*b)) return 0;
        a++; b++;
    }
    return *a == *b;
}

/* Case-insensitive substring test. */
static int containsCI(const char *hay, const char *needle)
{
    char h[BLEN], n[SLEN];
    size_t i;
    for (i = 0; hay[i] && i < sizeof h - 1; i++) h[i] = (char)tolower((unsigned char)hay[i]);
    h[i] = '\0';
    for (i = 0; needle[i] && i < sizeof n - 1; i++) n[i] = (char)tolower((unsigned char)needle[i]);
    n[i] = '\0';
    return strstr(h, n) != NULL;
}

static unsigned long hashPassword(const char *s)
{
    unsigned long h = 5381UL;
    while (*s) h = ((h << 5) + h) + (unsigned char)*s++;
    return h;
}

static void pause_(void)
{
    char tmp[16];
    readLine("Press Enter to continue...", tmp, sizeof tmp);
}

/* ------------------------------------------------------------------ */
/* File handling                                                       */
/* ------------------------------------------------------------------ */
static int saveUsers(void)
{
    int ok;
    FILE *f = fopen(USERS_FILE, "wb");
    if (!f) { printf("Error: cannot write %s\n", USERS_FILE); return 0; }
    ok = fwrite(&userCount, sizeof(int), 1, f) == 1 &&
         (userCount == 0 || fwrite(users, sizeof(User), (size_t)userCount, f) == (size_t)userCount);
    if (fclose(f) != 0) ok = 0;
    if (!ok) printf("Error: failed writing %s\n", USERS_FILE);
    return ok;
}

static int saveEmails(void)
{
    int ok;
    FILE *f = fopen(EMAILS_FILE, "wb");
    if (!f) { printf("Error: cannot write %s\n", EMAILS_FILE); return 0; }
    ok = fwrite(&nextId, sizeof(int), 1, f) == 1 &&
         fwrite(&emailCount, sizeof(int), 1, f) == 1 &&
         (emailCount == 0 || fwrite(emails, sizeof(Email), (size_t)emailCount, f) == (size_t)emailCount);
    if (fclose(f) != 0) ok = 0;
    if (!ok) printf("Error: failed writing %s\n", EMAILS_FILE);
    return ok;
}

static int saveFolders(void)
{
    int ok;
    FILE *f = fopen(FOLDERS_FILE, "wb");
    if (!f) { printf("Error: cannot write %s\n", FOLDERS_FILE); return 0; }
    ok = fwrite(&folderCount, sizeof(int), 1, f) == 1 &&
         (folderCount == 0 || fwrite(folders, sizeof(Folder), (size_t)folderCount, f) == (size_t)folderCount);
    if (fclose(f) != 0) ok = 0;
    if (!ok) printf("Error: failed writing %s\n", FOLDERS_FILE);
    return ok;
}

static void loadAll(void)
{
    FILE *f;
    int n, i, maxId = 0;

    f = fopen(USERS_FILE, "rb");
    if (f) {
        if (fread(&n, sizeof(int), 1, f) == 1 && n >= 0 && n <= MAX_USERS &&
            (n == 0 || fread(users, sizeof(User), (size_t)n, f) == (size_t)n))
            userCount = n;
        else
            printf("Warning: %s is damaged; starting with no users.\n", USERS_FILE);
        fclose(f);
    }

    f = fopen(EMAILS_FILE, "rb");
    if (f) {
        int nid;
        if (fread(&nid, sizeof(int), 1, f) == 1 && fread(&n, sizeof(int), 1, f) == 1 &&
            n >= 0 && n <= MAX_EMAILS &&
            (n == 0 || fread(emails, sizeof(Email), (size_t)n, f) == (size_t)n)) {
            emailCount = n;
            nextId = nid;
        } else
            printf("Warning: %s is damaged; starting with no emails.\n", EMAILS_FILE);
        fclose(f);
    }
    for (i = 0; i < emailCount; i++)
        if (emails[i].id > maxId) maxId = emails[i].id;
    if (nextId <= maxId) nextId = maxId + 1;
    if (nextId < 1) nextId = 1;

    f = fopen(FOLDERS_FILE, "rb");
    if (f) {
        if (fread(&n, sizeof(int), 1, f) == 1 && n >= 0 && n <= MAX_FOLDERS &&
            (n == 0 || fread(folders, sizeof(Folder), (size_t)n, f) == (size_t)n))
            folderCount = n;
        else
            printf("Warning: %s is damaged; starting with no folders.\n", FOLDERS_FILE);
        fclose(f);
    }
}

/* ------------------------------------------------------------------ */
/* Users                                                               */
/* ------------------------------------------------------------------ */
static int findUser(const char *name)
{
    int i;
    for (i = 0; i < userCount; i++)
        if (strcmp(users[i].username, name) == 0) return i;
    return -1;
}

static int validUsername(const char *s)
{
    size_t i, len = strlen(s);
    if (len < 3 || len > 20) return 0;
    for (i = 0; i < len; i++)
        if (!isalnum((unsigned char)s[i]) && s[i] != '_') return 0;
    return 1;
}

static int validPassword(const char *s)
{
    size_t i, len = strlen(s);
    if (len < 4 || len > 20) return 0;
    for (i = 0; i < len; i++)
        if (isspace((unsigned char)s[i])) return 0;
    return 1;
}

static void registerUser(void)
{
    char name[64], p1[64], p2[64];
    if (userCount >= MAX_USERS) { printf("User limit reached.\n"); return; }
    readLine("Choose username (3-20 letters/digits/underscore): ", name, sizeof name);
    toLowerStr(name);
    if (!validUsername(name)) { printf("Invalid username.\n"); return; }
    if (findUser(name) >= 0) { printf("Username already taken.\n"); return; }
    readLine("Choose password (4-20 chars, no spaces): ", p1, sizeof p1);
    if (!validPassword(p1)) { printf("Invalid password.\n"); return; }
    readLine("Confirm password: ", p2, sizeof p2);
    if (strcmp(p1, p2) != 0) { printf("Passwords do not match.\n"); return; }
    strcpy(users[userCount].username, name);
    users[userCount].pwHash = hashPassword(p1);
    userCount++;
    if (!saveUsers()) { userCount--; return; }
    printf("Registration successful. You can now log in.\n");
}

static int loginUser(void)
{
    char name[64], pw[64];
    int attempt, idx;
    for (attempt = 1; attempt <= 3; attempt++) {
        readLine("Username: ", name, sizeof name);
        toLowerStr(name);
        readLine("Password: ", pw, sizeof pw);
        idx = findUser(name);
        if (idx >= 0 && users[idx].pwHash == hashPassword(pw)) {
            printf("Welcome, %s!\n", users[idx].username);
            return idx;
        }
        printf("Invalid username or password (%d/3).\n", attempt);
    }
    return -1;
}

/* ------------------------------------------------------------------ */
/* Email core                                                          */
/* ------------------------------------------------------------------ */
static void currentDate(char *out)
{
    time_t t = time(NULL);
    struct tm *tmv = localtime(&t);
    if (tmv == NULL || strftime(out, DLEN, "%Y-%m-%d %H:%M", tmv) == 0)
        strcpy(out, "unknown");
}

static void fillEmail(Email *e, const char *owner, int box, const char *sender,
                      const char *recipient, const char *subject, const char *body,
                      const char *date, int isRead)
{
    memset(e, 0, sizeof *e);
    e->id = nextId++;
    strcpy(e->owner, owner);
    e->box = box;
    strcpy(e->sender, sender);
    strcpy(e->recipient, recipient);
    strncpy(e->subject, subject, SLEN - 1);
    strncpy(e->body, body, BLEN - 1);
    strcpy(e->date, date);
    e->isRead = isRead;
}

static int sendMail(const char *from, const char *to, const char *subject, const char *body)
{
    char date[DLEN];
    int oldCount = emailCount, oldId = nextId;
    if (emailCount + 2 > MAX_EMAILS) { printf("Mail storage is full.\n"); return 0; }
    currentDate(date);
    fillEmail(&emails[emailCount++], to,   BOX_INBOX, from, to, subject, body, date, 0);
    fillEmail(&emails[emailCount++], from, BOX_SENT,  from, to, subject, body, date, 1);
    if (!saveEmails()) { emailCount = oldCount; nextId = oldId; return 0; }
    return 1;
}

static int countUnread(const char *user)
{
    int i, n = 0;
    for (i = 0; i < emailCount; i++)
        if (strcmp(emails[i].owner, user) == 0 && emails[i].box == BOX_INBOX &&
            emails[i].folder[0] == '\0' && !emails[i].isRead)
            n++;
    return n;
}

static void composeMail(const char *user, const char *replyTo, const char *replySubject)
{
    char to[64], subject[SLEN], body[BLEN];
    if (replyTo) {
        strcpy(to, replyTo);
        strcpy(subject, replySubject);
        printf("Replying to %s - Subject: %s\n", to, subject);
    } else {
        readLine("To (username): ", to, sizeof to);
        toLowerStr(to);
        if (findUser(to) < 0) { printf("Recipient '%s' is not a registered user.\n", to); return; }
        readLine("Subject: ", subject, sizeof subject);
        if (subject[0] == '\0') { printf("Subject cannot be empty.\n"); return; }
    }
    readBody(body, sizeof body);
    if (body[0] == '\0') { printf("Message is empty. Cancelled.\n"); return; }
    if (sendMail(user, to, subject, body)) printf("Email sent to %s.\n", to);
}

/* ------------------------------------------------------------------ */
/* Folders                                                             */
/* ------------------------------------------------------------------ */
/* Fills list[] with indices of this user's folders; returns count. */
static int userFolders(const char *user, int *list)
{
    int i, n = 0;
    for (i = 0; i < folderCount; i++)
        if (strcmp(folders[i].owner, user) == 0) list[n++] = i;
    return n;
}

static void createFolder(const char *user)
{
    char name[64];
    int i;
    if (folderCount >= MAX_FOLDERS) { printf("Folder limit reached.\n"); return; }
    readLine("New folder name (1-20 chars): ", name, sizeof name);
    if (name[0] == '\0' || strlen(name) > 20) { printf("Invalid folder name.\n"); return; }
    for (i = 0; i < folderCount; i++)
        if (strcmp(folders[i].owner, user) == 0 && eqCI(folders[i].name, name)) {
            printf("Folder already exists.\n");
            return;
        }
    strcpy(folders[folderCount].owner, user);
    strcpy(folders[folderCount].name, name);
    folderCount++;
    if (!saveFolders()) { folderCount--; return; }
    printf("Folder '%s' created.\n", name);
}

static void moveToFolder(const char *user, Email *e)
{
    int list[MAX_FOLDERS], n, i, c;
    n = userFolders(user, list);
    if (n == 0) { printf("You have no folders. Create one from the Folders menu first.\n"); return; }
    printf("Move to:\n");
    for (i = 0; i < n; i++) printf("  %d. %s\n", i + 1, folders[list[i]].name);
    printf("  %d. (No folder - back to %s)\n", n + 1, e->box == BOX_INBOX ? "Inbox" : "Sent items");
    c = readInt("Choice (0 = cancel): ", 0, n + 1);
    if (c == 0) return;
    if (c == n + 1) e->folder[0] = '\0';
    else strcpy(e->folder, folders[list[c - 1]].name);
    if (saveEmails()) printf("Email moved.\n");
}

/* ------------------------------------------------------------------ */
/* Viewing / browsing                                                  */
/* ------------------------------------------------------------------ */
static void showEmail(const Email *e)
{
    printf("\n==================================================\n");
    printf("ID      : %d\n", e->id);
    printf("From    : %s\n", e->sender);
    printf("To      : %s\n", e->recipient);
    printf("Date    : %s\n", e->date);
    printf("Subject : %s\n", e->subject);
    printf("Folder  : %s%s\n", e->folder[0] ? e->folder : (e->box == BOX_INBOX ? "Inbox" : "Sent"),
           e->starred ? "   [STARRED]" : "");
    printf("--------------------------------------------------\n");
    printf("%s", e->body);
    printf("==================================================\n");
}

/* Returns 1 if the list should be refreshed after returning (always true here). */
static void openEmail(const char *user, int index)
{
    for (;;) {
        Email *e = &emails[index];
        int c, canReply = (e->box == BOX_INBOX);
        if (strcmp(e->owner, user) != 0) return;           /* safety: only own emails */
        if (e->box == BOX_INBOX && !e->isRead) { e->isRead = 1; saveEmails(); }
        showEmail(e);
        printf("1. %s\n", canReply ? "Reply" : "(Reply unavailable for sent items)");
        printf("2. Delete\n3. %s\n4. Move to folder\n0. Back\n",
               e->starred ? "Unstar" : "Star");
        c = readInt("Choice: ", 0, 4);
        if (c == 0) return;
        if (c == 1) {
            if (!canReply) { printf("You can only reply to received emails.\n"); continue; }
            if (findUser(e->sender) < 0) { printf("Sender no longer exists.\n"); continue; }
            {
                char to[ULEN], subj[SLEN];
                strcpy(to, e->sender);
                if (strncmp(e->subject, "Re: ", 4) == 0) strcpy(subj, e->subject);
                else { strcpy(subj, "Re: "); strncat(subj, e->subject, SLEN - 1 - 4); }
                composeMail(user, to, subj);
            }
        } else if (c == 2) {
            char ans[16];
            readLine("Delete this email? (y/n): ", ans, sizeof ans);
            if (ans[0] == 'y' || ans[0] == 'Y') {
                int i;
                for (i = index; i < emailCount - 1; i++) emails[i] = emails[i + 1];
                emailCount--;
                if (saveEmails()) printf("Email deleted.\n");
                return;
            }
        } else if (c == 3) {
            e->starred = !e->starred;
            if (saveEmails()) printf(e->starred ? "Email starred.\n" : "Email unstarred.\n");
        } else if (c == 4) {
            moveToFolder(user, e);
        }
    }
}

static int matches(const Email *e, const char *user, int view, const char *arg, int stype)
{
    if (strcmp(e->owner, user) != 0) return 0;
    switch (view) {
    case V_INBOX:   return e->box == BOX_INBOX && e->folder[0] == '\0';
    case V_SENT:    return e->box == BOX_SENT  && e->folder[0] == '\0';
    case V_FOLDER:  return strcmp(e->folder, arg) == 0;
    case V_STARRED: return e->starred;
    case V_SEARCH:
        if (stype == S_SENDER)  return containsCI(e->sender, arg) || containsCI(e->recipient, arg);
        if (stype == S_SUBJECT) return containsCI(e->subject, arg);
        return containsCI(e->body, arg);
    }
    return 0;
}

static void browse(const char *user, int view, const char *arg, int stype, const char *title)
{
    int idx[MAX_EMAILS];
    for (;;) {
        int n = 0, i, c;
        for (i = emailCount - 1; i >= 0; i--)          /* newest first */
            if (matches(&emails[i], user, view, arg, stype)) idx[n++] = i;

        printf("\n=== %s ===\n", title);
        if (view == V_INBOX) printf("Unread: %d  |  Total: %d\n", countUnread(user), n);
        else printf("Total: %d\n", n);
        if (n == 0) {
            printf("(no emails)\n");
            pause_();
            return;
        }
        printf("%-4s %-6s %-3s %-3s %-16s %-30s %s\n", "No.", "ID", "Sts", "*", "From/To", "Subject", "Date");
        for (i = 0; i < n; i++) {
            const Email *e = &emails[idx[i]];
            char who[ULEN + 4], subj[31];
            if (e->box == BOX_INBOX) snprintf(who, sizeof who, "%s", e->sender);
            else snprintf(who, sizeof who, "To:%s", e->recipient);
            strncpy(subj, e->subject, 30); subj[30] = '\0';
            printf("%-4d %-6d %-3s %-3s %-16.16s %-30s %s\n", i + 1, e->id,
                   (e->box == BOX_INBOX && !e->isRead) ? "NEW" : "",
                   e->starred ? "*" : "", who, subj, e->date);
        }
        c = readInt("Enter number to open (0 = back): ", 0, n);
        if (c == 0) return;
        openEmail(user, idx[c - 1]);
    }
}

/* ------------------------------------------------------------------ */
/* Menus                                                               */
/* ------------------------------------------------------------------ */
static void searchMenu(const char *user)
{
    char kw[SLEN], title[160];
    int t;
    printf("\nSearch by:\n1. Sender/recipient\n2. Subject\n3. Message word\n0. Back\n");
    t = readInt("Choice: ", 0, 3);
    if (t == 0) return;
    readLine("Keyword: ", kw, sizeof kw);
    if (kw[0] == '\0') { printf("Keyword cannot be empty.\n"); return; }
    snprintf(title, sizeof title, "Search results for \"%.100s\"", kw);
    browse(user, V_SEARCH, kw, t, title);
}

static void foldersMenu(const char *user)
{
    for (;;) {
        int c;
        printf("\n--- Folders ---\n1. Create folder\n2. Open folder\n0. Back\n");
        c = readInt("Choice: ", 0, 2);
        if (c == 0) return;
        if (c == 1) createFolder(user);
        else {
            int list[MAX_FOLDERS], n, i, k;
            char title[64];
            n = userFolders(user, list);
            if (n == 0) { printf("You have no folders yet.\n"); continue; }
            for (i = 0; i < n; i++) printf("  %d. %s\n", i + 1, folders[list[i]].name);
            k = readInt("Open folder number (0 = cancel): ", 0, n);
            if (k == 0) continue;
            snprintf(title, sizeof title, "Folder: %s", folders[list[k - 1]].name);
            browse(user, V_FOLDER, folders[list[k - 1]].name, 0, title);
        }
    }
}

static void userMenu(const char *user)
{
    for (;;) {
        int c;
        printf("\n===== MAIL: %s =====\n", user);
        printf("1. Inbox (%d unread)\n2. Compose\n3. Sent items\n4. Starred\n"
               "5. Search\n6. Folders\n0. Logout\n", countUnread(user));
        c = readInt("Choice: ", 0, 6);
        switch (c) {
        case 1: browse(user, V_INBOX, "", 0, "INBOX"); break;
        case 2: composeMail(user, NULL, NULL); break;
        case 3: browse(user, V_SENT, "", 0, "SENT ITEMS"); break;
        case 4: browse(user, V_STARRED, "", 0, "STARRED"); break;
        case 5: searchMenu(user); break;
        case 6: foldersMenu(user); break;
        case 0: return;
        }
    }
}

int main(void)
{
    loadAll();
    for (;;) {
        int c;
        printf("\n===== EMAIL INBOX MANAGEMENT SYSTEM =====\n");
        printf("1. Register\n2. Login\n0. Exit\n");
        c = readInt("Choice: ", 0, 2);
        if (c == 0) { printf("Goodbye!\n"); return 0; }
        if (c == 1) registerUser();
        else {
            int u = loginUser();
            if (u >= 0) {
                char name[ULEN];
                strcpy(name, users[u].username);
                userMenu(name);
            } else
                printf("Too many failed attempts.\n");
        }
    }
}
