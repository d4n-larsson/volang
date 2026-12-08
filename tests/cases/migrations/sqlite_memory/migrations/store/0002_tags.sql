-- a tag per note
alter table notes add column tag text;
create index notes_tag on notes(tag);
