//! A newline-delimited JSON bridge for the Blood frontend (`blood/`).
//!
//! The Blood window runs as its own process. It starts `zapfast-bridge` and
//! they talk through two files in one folder: the UI appends commands to
//! `commands.ndjson`, the bridge appends events to `events.ndjson`. With
//! `--mock` the bridge serves canned chats instead of opening an account, so
//! the frontend can be developed and tested without a link.

use std::collections::HashMap;
use std::fs::{self, OpenOptions};
use std::io::{Read, Seek, SeekFrom, Write};
use std::path::{Path, PathBuf};
use std::time::Duration;

use serde::{Deserialize, Serialize};

use crate::account::Account;
use crate::backend::{Command, Event, LinkStatus, Waker};
use crate::model::{AccountId, Chat, Message};
use crate::paths::AppDirs;
use crate::settings::{AccountRoster, Settings};

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct ChatRow {
    pub id: String,
    pub name: String,
    pub preview: String,
    pub unread: u64,
    pub time: i64,
    pub pinned: bool,
    pub archived: bool,
}

#[derive(Clone, Debug, Default, PartialEq, Eq, Serialize, Deserialize)]
#[serde(default)]
pub struct MessageRow {
    pub id: String,
    pub from_me: bool,
    pub sender: String,
    pub text: String,
    pub time: i64,
}

#[derive(Serialize)]
struct ChatsEvent<'a> {
    event: &'static str,
    chats: &'a [ChatRow],
}

#[derive(Serialize)]
struct MessagesEvent<'a> {
    event: &'static str,
    chat: &'a str,
    messages: &'a [MessageRow],
}

#[derive(Serialize)]
struct CallsEvent<'a> {
    event: &'static str,
    calls: &'a [MessageRow],
}

#[derive(Serialize)]
struct LinkEvent<'a> {
    event: &'static str,
    status: &'a str,
}

#[derive(Serialize)]
struct ErrorEvent<'a> {
    event: &'static str,
    status: &'a str,
}

#[derive(Debug, Default, Deserialize)]
#[serde(default)]
struct CommandIn {
    cmd: String,
    chat: String,
    text: String,
}

fn main_dir() -> PathBuf {
    std::env::var_os("ZAPFAST_BRIDGE_DIR")
        .map(PathBuf::from)
        .unwrap_or_else(|| std::env::temp_dir().join("zapfast-blood"))
}

fn link_label(status: &LinkStatus) -> &'static str {
    match status {
        LinkStatus::Starting => "starting",
        LinkStatus::Unlinked { .. } => "unlinked",
        LinkStatus::Connecting => "connecting",
        LinkStatus::Connected => "connected",
        LinkStatus::Disconnected { .. } => "disconnected",
        LinkStatus::LoggedOut => "logged_out",
        LinkStatus::Failed(_) => "failed",
    }
}

fn chat_row(chat: &Chat) -> ChatRow {
    ChatRow {
        id: chat.id.clone(),
        name: chat.name.clone(),
        preview: chat
            .last
            .as_ref()
            .map(|last| last.summary.clone())
            .unwrap_or_default(),
        unread: u64::from(chat.unread),
        time: chat.last_activity,
        pinned: chat.pinned,
        archived: chat.archived,
    }
}

fn message_row(message: &Message) -> MessageRow {
    MessageRow {
        id: message.id.clone(),
        from_me: message.from_me,
        sender: message
            .sender_name
            .clone()
            .unwrap_or_else(|| message.sender.clone()),
        text: message.summary(),
        time: message.timestamp,
    }
}

struct Events {
    path: PathBuf,
}

impl Events {
    fn emit<T: Serialize>(&self, value: &T) {
        let Ok(line) = serde_json::to_string(value) else {
            return;
        };
        if let Ok(mut file) = OpenOptions::new()
            .create(true)
            .append(true)
            .open(&self.path)
        {
            let _ = writeln!(file, "{line}");
        }
    }

    fn chats(&self, chats: &[ChatRow]) {
        self.emit(&ChatsEvent {
            event: "chats",
            chats,
        });
    }

    fn messages(&self, chat: &str, messages: &[MessageRow]) {
        self.emit(&MessagesEvent {
            event: "messages",
            chat,
            messages,
        });
    }

    fn calls(&self, calls: &[MessageRow]) {
        self.emit(&CallsEvent {
            event: "calls",
            calls,
        });
    }

    fn link(&self, status: &str) {
        self.emit(&LinkEvent {
            event: "link",
            status,
        });
    }

    fn error(&self, message: &str) {
        self.emit(&ErrorEvent {
            event: "error",
            status: message,
        });
    }
}

struct CommandReader {
    path: PathBuf,
    offset: u64,
    pending: String,
}

impl CommandReader {
    fn new(path: PathBuf) -> Self {
        Self {
            path,
            offset: 0,
            pending: String::new(),
        }
    }

    fn poll(&mut self) -> Vec<CommandIn> {
        let mut out = Vec::new();
        let Ok(mut file) = OpenOptions::new().read(true).open(&self.path) else {
            return out;
        };
        if file.seek(SeekFrom::Start(self.offset)).is_err() {
            return out;
        }
        let mut fresh = String::new();
        if file.read_to_string(&mut fresh).is_err() {
            return out;
        }
        self.offset += fresh.len() as u64;
        self.pending.push_str(&fresh);
        while let Some(at) = self.pending.find('\n') {
            let line = self.pending[..at].trim().to_owned();
            self.pending.drain(..=at);
            if line.is_empty() {
                continue;
            }
            if let Ok(command) = serde_json::from_str::<CommandIn>(&line) {
                out.push(command);
            }
        }
        out
    }
}

fn open_events(dir: &Path) -> Events {
    Events {
        path: dir.join("events.ndjson"),
    }
}

fn open_commands(dir: &Path) -> CommandReader {
    CommandReader::new(dir.join("commands.ndjson"))
}

/// Serves the canned chats `--mock` uses.
fn run_mock(events: &Events, reader: &mut CommandReader) -> i32 {
    let mut chats: Vec<ChatRow> = vec![
        ChatRow {
            id: "alice@s.whatsapp.net".into(),
            name: "Alice".into(),
            preview: "Are we still on for lunch?".into(),
            unread: 2,
            time: 1_765_000_000,
            ..ChatRow::default()
        },
        ChatRow {
            id: "design@g.us".into(),
            name: "Design team".into(),
            preview: "Marta: pushed the new palette".into(),
            time: 1_764_999_000,
            ..ChatRow::default()
        },
        ChatRow {
            id: "bob@s.whatsapp.net".into(),
            name: "Bob".into(),
            preview: "See you there".into(),
            time: 1_764_990_000,
            ..ChatRow::default()
        },
    ];
    let mut messages: HashMap<String, Vec<MessageRow>> = HashMap::new();
    messages.insert(
        "alice@s.whatsapp.net".into(),
        vec![
            MessageRow {
                id: "m1".into(),
                from_me: false,
                sender: "Alice".into(),
                text: "Hey! Are we still on for lunch?".into(),
                time: 1_764_999_900,
            },
            MessageRow {
                id: "m2".into(),
                from_me: true,
                sender: "Me".into(),
                text: "Yes, noon at the usual place.".into(),
                time: 1_765_000_000,
            },
        ],
    );
    messages.insert(
        "design@g.us".into(),
        vec![MessageRow {
            id: "m3".into(),
            from_me: false,
            sender: "Marta".into(),
            text: "Pushed the new palette, have a look.".into(),
            time: 1_764_999_000,
        }],
    );
    messages.insert(
        "bob@s.whatsapp.net".into(),
        vec![MessageRow {
            id: "m4".into(),
            from_me: false,
            sender: "Bob".into(),
            text: "See you there".into(),
            time: 1_764_990_000,
        }],
    );

    events.chats(&chats);
    events.link("connected");
    let mut next_id = 5u64;

    loop {
        for command in reader.poll() {
            match command.cmd.as_str() {
                "open_chat" => {
                    if let Some(chat) = chats.iter_mut().find(|chat| chat.id == command.chat) {
                        chat.unread = 0;
                        let rows = messages.get(&chat.id).cloned().unwrap_or_default();
                        events.messages(&chat.id, &rows);
                        events.chats(&chats);
                    }
                }
                "send_text" => {
                    let text = command.text.trim().to_owned();
                    if text.is_empty() || command.chat.is_empty() {
                        continue;
                    }
                    let row = MessageRow {
                        id: format!("m{next_id}"),
                        from_me: true,
                        sender: "Me".into(),
                        text: text.clone(),
                        time: 1_765_000_100 + next_id as i64,
                    };
                    next_id += 1;
                    let rows = messages.entry(command.chat.clone()).or_default();
                    rows.push(row);
                    if let Some(chat) = chats.iter_mut().find(|chat| chat.id == command.chat) {
                        chat.preview = text;
                    }
                    let rows = messages
                        .get(&command.chat)
                        .cloned()
                        .unwrap_or_default();
                    events.messages(&command.chat, &rows);
                    events.chats(&chats);
                }
                "mark_read" => {
                    if let Some(chat) = chats.iter_mut().find(|chat| chat.id == command.chat) {
                        chat.unread = 0;
                        events.chats(&chats);
                    }
                }
                "shutdown" => return 0,
                _ => {}
            }
        }
        std::thread::sleep(Duration::from_millis(15));
    }
}

/// Drives the first account with the headless worker.
fn run_real(events: &Events, reader: &mut CommandReader) -> i32 {
    let dirs = AppDirs::discover();
    let settings = Settings::load(&dirs.settings_file());
    let roster = AccountRoster::load(&dirs.accounts_file()).unwrap_or_default();
    let waker = Waker::default();
    let first = roster
        .order
        .first()
        .cloned()
        .unwrap_or_else(|| roster.active.clone());
    let Some(id) = AccountId::parse(&first) else {
        events.error("no valid account id");
        return 1;
    };
    let mut account = match Account::spawn(&dirs, id, &settings, &waker) {
        Ok(account) => account,
        Err(error) => {
            events.error(&format!("could not open the account: {error}"));
            return 1;
        }
    };
    if let Some(start) = account.backend.take_startup() {
        let _ = start.send(());
    }
    account.backend.send(Command::LoadCallLog);
    events.link("starting");
    let mut chats: Vec<ChatRow> = Vec::new();

    loop {
        for command in reader.poll() {
            match command.cmd.as_str() {
                "open_chat" => {
                    if command.chat.is_empty() {
                        continue;
                    }
                    account.backend.send(Command::LoadChat {
                        chat: command.chat.clone(),
                        before: None,
                    });
                    account.backend.send(Command::MarkRead {
                        chat: command.chat,
                        receipts: false,
                    });
                }
                "send_text" => {
                    if command.chat.is_empty() || command.text.trim().is_empty() {
                        continue;
                    }
                    account.backend.send(Command::SendText {
                        chat: command.chat,
                        text: command.text,
                        quoting: None,
                        mentions: Vec::new(),
                        preview: None,
                    });
                }
                "mark_read" => {
                    if !command.chat.is_empty() {
                        account.backend.send(Command::MarkRead {
                            chat: command.chat,
                            receipts: false,
                        });
                    }
                }
                "shutdown" => {
                    account.backend.request_shutdown();
                    return 0;
                }
                _ => {}
            }
        }
        for event in account.backend.poll() {
            match event {
                Event::Chats(list) => {
                    chats = list.iter().map(chat_row).collect();
                    events.chats(&chats);
                }
                Event::ChatUpdated(chat) => {
                    let row = chat_row(&chat);
                    match chats.iter_mut().find(|existing| existing.id == row.id) {
                        Some(existing) => *existing = row,
                        None => chats.push(row),
                    }
                    events.chats(&chats);
                }
                Event::Messages {
                    chat, messages, ..
                } => {
                    let rows: Vec<MessageRow> = messages.iter().map(message_row).collect();
                    events.messages(&chat, &rows);
                }
                Event::CallLog(messages) => {
                    let rows: Vec<MessageRow> = messages.iter().map(message_row).collect();
                    events.calls(&rows);
                }
                Event::Link(status) => events.link(link_label(&status)),
                Event::Error(error) => events.error(&error),
                _ => {}
            }
        }
        std::thread::sleep(Duration::from_millis(15));
    }
}

/// Entry point of the `zapfast-bridge` binary. Returns the exit status.
pub fn main() -> i32 {
    let mock = std::env::args().any(|arg| arg == "--mock");
    let dir = main_dir();
    if let Err(error) = fs::create_dir_all(&dir) {
        eprintln!("zapfast-bridge: could not create {}: {error}", dir.display());
        return 1;
    }
    let events = open_events(&dir);
    let mut reader = open_commands(&dir);
    if mock {
        run_mock(&events, &mut reader)
    } else {
        run_real(&events, &mut reader)
    }
}

#[cfg(test)]
mod tests {
    use super::*;

    fn temp_bridge() -> PathBuf {
        let dir = std::env::temp_dir().join(format!(
            "zapfast-bridge-test-{}-{}",
            std::process::id(),
            std::time::SystemTime::now()
                .duration_since(std::time::UNIX_EPOCH)
                .unwrap()
                .as_nanos()
        ));
        fs::create_dir_all(&dir).unwrap();
        dir
    }

    #[test]
    fn command_reader_splits_partial_lines() {
        let dir = temp_bridge();
        let path = dir.join("commands.ndjson");
        fs::write(&path, "{\"cmd\":\"open_chat\",\"chat\":\"a\"}\n").unwrap();
        let mut reader = CommandReader::new(path.clone());
        let first = reader.poll();
        assert_eq!(first.len(), 1);
        assert_eq!(first[0].cmd, "open_chat");
        assert_eq!(first[0].chat, "a");

        let mut file = OpenOptions::new().append(true).open(&path).unwrap();
        write!(file, "{{\"cmd\":\"send_text\",\"chat\":\"a\",\"te").unwrap();
        assert_eq!(reader.poll().len(), 0);
        write!(file, "xt\":\"hi\"}}\n").unwrap();
        let second = reader.poll();
        assert_eq!(second.len(), 1);
        assert_eq!(second[0].cmd, "send_text");
        assert_eq!(second[0].text, "hi");
        let _ = fs::remove_dir_all(dir);
    }

    #[test]
    fn events_are_one_json_object_per_line() {
        let dir = temp_bridge();
        let events = open_events(&dir);
        events.chats(&[ChatRow {
            id: "a".into(),
            name: "Alice".into(),
            preview: "hi".into(),
            unread: 2,
            ..ChatRow::default()
        }]);
        events.link("connected");
        let contents = fs::read_to_string(dir.join("events.ndjson")).unwrap();
        let lines: Vec<&str> = contents.lines().collect();
        assert_eq!(lines.len(), 2);
        let chat: serde_json::Value = serde_json::from_str(lines[0]).unwrap();
        assert_eq!(chat["event"], "chats");
        assert_eq!(chat["chats"][0]["name"], "Alice");
        assert_eq!(chat["chats"][0]["unread"], 2);
        let link: serde_json::Value = serde_json::from_str(lines[1]).unwrap();
        assert_eq!(link["event"], "link");
        assert_eq!(link["status"], "connected");
        let _ = fs::remove_dir_all(dir);
    }

    #[test]
    fn message_rows_carry_summary_and_sender() {
        let message = Message {
            id: "m1".into(),
            chat: "a".into(),
            sender: "42@s.whatsapp.net".into(),
            sender_name: Some("Alice".into()),
            from_me: false,
            timestamp: 10,
            history_order: None,
            content: crate::model::Content::Text { text: "hello".into(), preview: None },
            status: crate::model::Delivery::None,
            delivered_at: None,
            read_at: None,
            quoted: None,
            reactions: Vec::new(),
            edited: false,
            mentions: Vec::new(),
            forwarded: false,
            thumbnail: None,
        };
        let row = message_row(&message);
        assert_eq!(row.sender, "Alice");
        assert_eq!(row.text, "hello");
        assert_eq!(row.time, 10);
    }
}
