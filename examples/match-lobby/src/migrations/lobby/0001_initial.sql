-- The players waiting for a match, and the matches a stop of the server interrupted.
create table waiting (player integer primary key, name text not null);
create table interrupted_rooms (room text primary key, a_name text not null, b_name text not null, heap integer not null);
