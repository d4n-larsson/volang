pragma foreign_keys = off;
create table author_new(id integer primary key, name text not null);
insert into author_new select id, name from author;
drop table author;
alter table author_new rename to author;
