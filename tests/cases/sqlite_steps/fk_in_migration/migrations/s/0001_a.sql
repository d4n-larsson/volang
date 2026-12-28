create table author(id integer primary key, name text);
create table book(id integer primary key, author integer not null references author(id) on delete cascade);
insert into author values (1, 'ana');
insert into book values (1, 1), (2, 1);
