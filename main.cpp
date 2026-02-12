#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "ext2fs.h"
#include <iostream>
#include <cstring>
#include <bits/stdc++.h>
using namespace std;
#define us uint32_t
bool ischanged;
us inode_count;
us block_count;
us reserved_block_count;
us free_block_count;
us free_inode_count;
us first_data_block;
us log_block_size;
us blocks_per_group;
us inodes_per_group;
us inode_size;
us block_size;
us first_non_reserved_inode;
us number_of_group;
int fd;
char file_identifier[32];
vector<vector<uint8_t>> block_bitmap, inode_bitmap;
us block_bitmap_size, inode_bitmap_size;
unordered_map<us, us> first_user_data_block;
unordered_map<us, us> sizes;
unordered_set<us> visited_blocks;
unordered_map<us, set<us>[4]> must_point;
unordered_map<us, us> pointed_to_pointer;
unordered_map<us, vector<us>> triples, doubles, singles, directs;//key: block_number, value: <pointer, size, type(0:regular file, 1:directory)>
vector<us> rem_inodes;
vector<vector<us>> rem_blocks[8]; //index: direct_file, single_file, double_file, triple_file,  direct_dir || size, block number
us type_of_current_data_block(us block)
{
    lseek(fd, block*block_size, SEEK_SET);
    /*Three type 
        return 0: Regular file
        return 1: Directory
        return 2: Indirect Pointer block
        return 3: Empty block
    */
    char block_data[block_size];
    read(fd, block_data, block_size);
    if(memcmp(block_data, file_identifier, 32) == 0) return 0;
    us pos = 0;
    while(pos < block_size)
    {
        ext2_dir_entry *dir_entry = (ext2_dir_entry *) (block_data + pos);
        if (dir_entry->inode != 0 && dir_entry->length > 0 && dir_entry->name_length > 0 && (dir_entry->file_type == EXT2_D_DTYPE or dir_entry -> file_type == EXT2_D_FTYPE))
        {
            return 1;
        }
        if(dir_entry->length == 0) break;
        pos += dir_entry ->length;
    }
    us *block_us = (us *)block_data;
    for (us i = 0; i < block_size / sizeof(us); i++) 
    {
        if (block_us[i] != 0) 
        {
            return 2;
        }
    }
    return 3;
}

vector<us> traverse_directory_entry_without_inode(us data_block_number) //pointer, size, type(0:regular file, 1:directory)
{
    char block_data[block_size];
    lseek(fd, data_block_number * block_size, SEEK_SET);
    read(fd, block_data, block_size);
    us pos = 0;
    vector<us> ans = {0, 1, 1};
    while(pos < block_size)
    {
        ext2_dir_entry *temp_dir_entry = (ext2_dir_entry *) (block_data + pos);
        if(temp_dir_entry -> inode == 0)
        {
            pos += temp_dir_entry -> length;
            continue;
        }
        char name[temp_dir_entry -> name_length + 1];
        mempcpy(name, temp_dir_entry -> name, temp_dir_entry -> name_length);
        name[temp_dir_entry -> name_length] = '\0';
        
        if(memcmp(name, ".", (us) 1) == 0 and temp_dir_entry ->name_length == 1)
        {
            ans[0] = temp_dir_entry -> inode;
        }
        else if(memcmp(name, "..", (us) 2) != 0 or temp_dir_entry ->name_length != 2)
        {
            if(pointed_to_pointer.count(temp_dir_entry -> inode))
            {
                ans[0] = pointed_to_pointer[temp_dir_entry -> inode];
            }
        }
        pos += temp_dir_entry -> length;
    }
    return ans;
}
vector<us> traverse_pointer_data_blocks_directly(us data_block_number) //, pointer, size, type(0:regular file, 1:directory) , (triple or double or single or direct) 
{
    
    if(visited_blocks.find(data_block_number) != visited_blocks.end())
    {   
        if(directs.count(data_block_number))
        {
            auto temp_vector = directs[data_block_number];
            directs.erase(data_block_number);
            temp_vector.push_back(0);
            return temp_vector;
        }
        else if(singles.count(data_block_number))
        {
            auto temp_vector = singles[data_block_number];
            singles.erase(data_block_number);
            temp_vector.push_back(1);
            return temp_vector;
        }
        else if(doubles.count(data_block_number))
        {
            auto temp_vector = doubles[data_block_number];
            doubles.erase(data_block_number);
            temp_vector.push_back(2);
            return temp_vector;
        }
        return {0, 1, 0, 0};
    }
    else
    {
        visited_blocks.insert(data_block_number);
        us type = type_of_current_data_block(data_block_number);
        switch (type)
        {
            case 0:
            {
                return {0, 1, 0, 0};
            }
            case 1:
            {
                auto temp_vector = traverse_directory_entry_without_inode(data_block_number);
                temp_vector.push_back(0);
                return temp_vector;
            }
            case 2:
            {
                us read_size = 0;
                us ans_pointer = 0, ans_size = 0, ans_type = 0, pointer_type = 0; 
                while(read_size < block_size)
                {
                    us temp_pointer;
                    lseek(fd, data_block_number*block_size + read_size, SEEK_SET);
                    read(fd, &temp_pointer, sizeof(us));
                    
                    if(temp_pointer != 0)
                    {
                        auto temp_vector = traverse_pointer_data_blocks_directly(temp_pointer);
                        if(temp_vector[0] != 0) ans_pointer = temp_vector[0];
                        ans_size += temp_vector[1];
                        ans_type = temp_vector[2];
                        pointer_type = temp_vector[3] + 1;
                    }
                    read_size += sizeof(us);
                }
                return {ans_pointer, ans_size + 1, ans_type, pointer_type};
            }
            case 3:
            {
                return {0, 1, 0, 0};
            }
        }
    }
    return {0, 1, 0, 0};
}
void helper_traverse_data_blocks_directly(us block_number)
{
    if(visited_blocks.find(block_number) != visited_blocks.end()) return;
    us type = type_of_current_data_block(block_number);
    switch(type)
    {
        case 0: //regular
            directs[block_number] = {0, 1, 0};
            break;
        case 1:
        {
            auto temp_vector = traverse_directory_entry_without_inode(block_number);
            directs[block_number] = temp_vector;
            break;
        }
        case 2:
        {
            auto temp_vector = traverse_pointer_data_blocks_directly(block_number);
            us pointer_type = temp_vector[3];
            temp_vector.pop_back();
            if(pointer_type == 1) singles[block_number] = temp_vector;
            else if(pointer_type == 2) doubles[block_number] = temp_vector;
            else if(pointer_type == 3) triples[block_number] = temp_vector;
            break;
        }
        case 3:
            return;
    }
    visited_blocks.insert(block_number); 
}

void traverse_data_blocks_directly()
{
    for(us i= 0; i < number_of_group; i++)
    {
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + i * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us pos2 = temp_bgd.inode_table +  inodes_per_group*inode_size/block_size + ((inodes_per_group*inode_size)%block_size != 0);
        first_user_data_block[i] = pos2;
        while(pos2%blocks_per_group != first_data_block and pos2 < block_count)
        {
            helper_traverse_data_blocks_directly(pos2);
            pos2++;
        }
    }
}

void append_new_blocks()
{
    for(auto &k: directs)
    {
        if(k.second[0] != 0)
        {
            ischanged = true;
            must_point[k.second[0]][0].insert(k.first);
        }
    }
    for(auto &k: singles)
    {
        if(k.second[0] != 0)
        {
            ischanged = true;
            must_point[k.second[0]][1].insert(k.first);
        }
    }
    for(auto &k: doubles)
    {
        if(k.second[0] != 0)
        {
            ischanged = true;
            must_point[k.second[0]][2].insert(k.first);
        }
    }
    for(auto &k: triples)
    {
        if(k.second[0] != 0)
        {
            ischanged = true;
            must_point[k.second[0]][3].insert(k.first);
        }
    }

}

void traverse_directory_entry_from_inode(us data_block_number, us inode_number)
{
    char block_data[block_size];
    lseek(fd, data_block_number * block_size, SEEK_SET);
    read(fd, block_data, block_size);
    us pos = 0;
    while(pos < block_size)
    {
        ext2_dir_entry *temp_dir_entry = (ext2_dir_entry *) (block_data + pos);
        
        if(temp_dir_entry -> inode == 0)
        {
            pos += temp_dir_entry -> length;
            continue;
        }
        char name[temp_dir_entry -> name_length + 1];
        mempcpy(name, temp_dir_entry -> name, temp_dir_entry -> name_length);
        name[temp_dir_entry -> name_length] = '\0';
        if(memcmp(name, "..", (us)2) == 0 and temp_dir_entry ->name_length == 2)
        {
            pointed_to_pointer[inode_number] = temp_dir_entry -> inode;
        }
        pos += temp_dir_entry -> length;
    }
    
}
us traverse_data_blocks_from_inode(us data_block_number, us inode_number, us level, us file_type)
{
    visited_blocks.insert(data_block_number);
    us type = 0;
    if(level) type = 2;
    else type = file_type;
    switch(type)
    {
        case 0://regular file
            return 1;
        case 1://directory
            traverse_directory_entry_from_inode(data_block_number, inode_number);
            return 1;
        case 2://pointer
        {
            us read_size = 0;
            us ans1 = 0;
            while(read_size < block_size)
            {
                us temp_pointer;
                lseek(fd, data_block_number*block_size + read_size, SEEK_SET);
                read(fd, &temp_pointer, sizeof(us));
                if(temp_pointer != 0) ans1 += traverse_data_blocks_from_inode(temp_pointer, inode_number, level - 1, file_type);
                read_size += sizeof(us);
            }
            return ans1 + 1;
        }
        case 3://empty
            return 1;

    }
    return 0;
}
void traverse_inodes() 
{
    for (us i = 0; i < number_of_group; i++) {
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + i * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        for (us j = 0; j < inodes_per_group; j++) {
            us current_inode = i * inodes_per_group + j + 1;
            sizes[current_inode] = 0;
            us pos2 = inode_table * block_size + j * inode_size;
            ext2_inode temp_inode;
            lseek(fd, pos2, SEEK_SET);
            read(fd, &temp_inode, sizeof(ext2_inode));
            if (temp_inode.deletion_time != 0 || temp_inode.block_count_512 == 0) continue;
            for (us k = 0; k < 12; k++) {
                if (temp_inode.direct_blocks[k] == 0) continue;
                sizes[current_inode] += traverse_data_blocks_from_inode(temp_inode.direct_blocks[k], current_inode, 0, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE);
            }
            if (temp_inode.single_indirect != 0) sizes[current_inode] += traverse_data_blocks_from_inode(temp_inode.single_indirect, current_inode, 1, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE);
            if (temp_inode.double_indirect != 0) sizes[current_inode] += traverse_data_blocks_from_inode(temp_inode.double_indirect, current_inode, 2, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE);
            if (temp_inode.triple_indirect != 0) sizes[current_inode] += traverse_data_blocks_from_inode(temp_inode.triple_indirect, current_inode, 3, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE);
            if(must_point.count(current_inode) == 0) continue; 
            auto temp_vector = must_point[current_inode];
            for(us i = 0; i < 4; i++)
            {
                auto it_set = temp_vector[i].begin();
                while(it_set != temp_vector[i].end())
                {
                    sizes[current_inode] += traverse_data_blocks_from_inode(*it_set, current_inode, i, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE);
                    it_set++;
                }
            }
        }
    }
}

void find_rem_inodes()
{
    for (us i = 0; i < number_of_group; i++) {
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + i * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        for (us j = 0; j < inodes_per_group; j++) {
            us current_inode = i * inodes_per_group + j + 1;
            us pos2 = inode_table * block_size + j * inode_size;
            ext2_inode temp_inode;
            lseek(fd, pos2, SEEK_SET);
            read(fd, &temp_inode, sizeof(ext2_inode));
            us coefficient = block_size/512;
            if(temp_inode.block_count_512 != sizes[current_inode]*coefficient) rem_inodes.push_back(current_inode);
        }
    }
}

void find_rem_blocks()
{
    for(auto &k: directs)
    {
        us block_number = k.first;
        us size = k.second[1];
        us type = k.second[2];
        rem_blocks[0 + type*4].push_back({size, block_number});
    }
    for(auto &k: singles)
    {
        us block_number = k.first;
        us size = k.second[1];
        us type = k.second[2];
        rem_blocks[1 + type*4].push_back({size, block_number});
    }
    for(auto &k: doubles)
    {
        us block_number = k.first;
        us size = k.second[1];
        us type = k.second[2];
        rem_blocks[2 + type*4].push_back({size, block_number});
    }
    for(auto &k: triples)
    {
        us block_number = k.first;
        us size = k.second[1];
        us type = k.second[2];
        rem_blocks[3 + type*4].push_back({size, block_number});
    }
}
//FIND FUNCTIONS
bool find_places_directs_dir(us i)
{
    if(i == rem_blocks[4].size()) return true;
    us size = rem_blocks[4][i][0], data_block_number = rem_blocks[4][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size)+ which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        us size1 = 0;
        for(us k = 0; k < 12; k++) size1 += (temp_inode.direct_blocks[k] != 0);
        if(must_point.count(cur_inode)) size1 += must_point[cur_inode][0].size();
        if((size1 >= 12) or ((temp_inode.mode & EXT2_I_DTYPE) != EXT2_I_DTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][0].insert(data_block_number);
        bool temp_ans = find_places_directs_dir(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][0].erase(data_block_number); 
    }
    return false;
}
bool find_places_directs_file(us i)
{
    if(i == rem_blocks[0].size()) return find_places_directs_dir(0);
    us size = rem_blocks[0][i][0], data_block_number = rem_blocks[0][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        us size1 = 0;
        for(us k = 0; k < 12; k++) size1 += (temp_inode.direct_blocks[k] != 0);
        if(must_point.count(cur_inode)) size1 += must_point[cur_inode][0].size();
        if((size1  >= 12) or ((temp_inode.mode & EXT2_I_FTYPE) != EXT2_I_FTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][0].insert(data_block_number);
        bool temp_ans = find_places_directs_file(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][0].erase(data_block_number); 
    }
    return false;
}
bool find_places_singles_dir(us i)
{
    if(i == rem_blocks[5].size()) return find_places_directs_file(0);
    us size = rem_blocks[5][i][0], data_block_number = rem_blocks[5][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        if(temp_inode.single_indirect != 0 or (must_point.count(cur_inode) != 0 and 
            must_point[cur_inode][1].size() != 0) or ((temp_inode.mode & EXT2_I_DTYPE) != EXT2_I_DTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][1].insert(data_block_number);
        bool temp_ans = find_places_singles_dir(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][1].erase(data_block_number); 
    }
    return false;
}
bool find_places_singles_file(us i)
{
    if(i == rem_blocks[1].size()) return find_places_singles_dir(0);
    us size = rem_blocks[1][i][0], data_block_number = rem_blocks[1][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        if(temp_inode.single_indirect != 0 or (must_point.count(cur_inode) != 0 and 
            must_point[cur_inode][1].size() != 0) or ((temp_inode.mode & EXT2_I_FTYPE) != EXT2_I_FTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][1].insert(data_block_number);
        bool temp_ans = find_places_singles_file(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][1].erase(data_block_number); 
    }
    return false;
}
bool find_places_doubles_dir(us i)
{
    if(i == rem_blocks[6].size()) return find_places_singles_file(0);
    us size = rem_blocks[6][i][0], data_block_number = rem_blocks[6][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        if(temp_inode.double_indirect != 0 or (must_point.count(cur_inode) != 0 and 
            must_point[cur_inode][2].size() != 0) or ((temp_inode.mode & EXT2_I_DTYPE) != EXT2_I_DTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][2].insert(data_block_number);
        bool temp_ans = find_places_doubles_dir(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][2].erase(data_block_number); 
    }
    return false;
}
bool find_places_doubles_file(us i)
{
    if(i == rem_blocks[2].size()) return find_places_doubles_dir(0);
    us size = rem_blocks[2][i][0], data_block_number = rem_blocks[2][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        if(temp_inode.double_indirect != 0 or (must_point.count(cur_inode) != 0 and 
            must_point[cur_inode][2].size() != 0) or ((temp_inode.mode & EXT2_I_FTYPE) != EXT2_I_FTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][2].insert(data_block_number);
        bool temp_ans = find_places_doubles_file(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][2].erase(data_block_number); 
    }
    return false;
}
bool find_places_triples_dir(us i)
{
    if(i == rem_blocks[7].size()) return find_places_doubles_file(0);
    us size = rem_blocks[7][i][0], data_block_number = rem_blocks[7][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos =max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        if(temp_inode.triple_indirect != 0 or (must_point.count(cur_inode) != 0 and 
            must_point[cur_inode][3].size() != 0) or ((temp_inode.mode & EXT2_I_DTYPE) != EXT2_I_DTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][3].insert(data_block_number);
        bool temp_ans = find_places_triples_dir(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][3].erase(data_block_number); 
    }
    return false;
}
bool find_places_triples_file(us i)
{
    if(i == rem_blocks[3].size()) return find_places_triples_dir(0);
    us size = rem_blocks[3][i][0], data_block_number = rem_blocks[3][i][1];
    for(us j = 0; j < rem_inodes.size(); j++)
    {
        us cur_inode = rem_inodes[j];
        us which_gr = (cur_inode - 1)/inodes_per_group;
        us which_ind = (cur_inode - 1)%inodes_per_group;
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + which_gr * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        us inode_table = temp_bgd.inode_table;
        us pos2 = inode_table*block_size + which_ind*inode_size;
        us coefficient = block_size/512;
        ext2_inode temp_inode;
        lseek(fd, pos2, SEEK_SET);
        read(fd, &temp_inode, sizeof(ext2_inode));
        if(temp_inode.triple_indirect != 0 or (must_point.count(cur_inode) != 0 and 
            must_point[cur_inode][3].size() != 0) or ((temp_inode.mode & EXT2_I_FTYPE) != EXT2_I_FTYPE)
            or ((sizes[cur_inode] + size)*coefficient > temp_inode.block_count_512)) continue;
        sizes[cur_inode] += size;
        must_point[cur_inode][3].insert(data_block_number);
        bool temp_ans = find_places_triples_file(i + 1);
        if(temp_ans) return true;
        sizes[cur_inode] -= size;
        must_point[cur_inode][3].erase(data_block_number); 
    }
    return false;
}

//block_bitmap recover functions
void recover_specific_block_bitmap(us block_group, us block_index)
{
    us byte_index = block_index/8;
    us bit_index = block_index%8;
    block_bitmap[block_group][byte_index] = block_bitmap[block_group][byte_index] | (1 << bit_index);
}
void recover_specific_inode_bitmap(us block_group, us block_index)
{
    us byte_index = block_index/8;
    us bit_index = block_index%8;
    inode_bitmap[block_group][byte_index] = inode_bitmap[block_group][byte_index] | (1<<bit_index);
}
void recover_block_bitmap_without_data_blocks()
{
    for(us i = 0; i < number_of_group; i++)
    {
        us start = i*blocks_per_group + first_data_block;
        us end = first_user_data_block[i];
        for(us j = start; j < end; j++) recover_specific_block_bitmap(i, j - start);
    }
    if((block_count - first_data_block)%blocks_per_group == 0) return;
    us start = (block_count - first_data_block)%blocks_per_group;
    for(us i = start; i < blocks_per_group; i++) recover_specific_block_bitmap(number_of_group - 1, i - start);
}
//inode_bitmap recover functions
void traverse_specific_inode(us cur_inode, us print_level, us print);
void traverse_specific_directory_entry(us data_block_number, us print_level, us print)
{
    char block_data[block_size];
    lseek(fd, data_block_number * block_size, SEEK_SET);
    read(fd, block_data, block_size);
    us pos = 0;
    while(pos < block_size)
    {
        ext2_dir_entry *temp_dir_entry = (ext2_dir_entry *) (block_data + pos);
        if(temp_dir_entry -> inode == 0)
        {
            pos += temp_dir_entry -> length;
            continue;
        }
        char name[temp_dir_entry -> name_length + 1];
        mempcpy(name, temp_dir_entry -> name, temp_dir_entry -> name_length);
        name[temp_dir_entry -> name_length] = '\0';
        if((memcmp(name, "..", (us)2) != 0 or temp_dir_entry ->name_length != 2) and (memcmp(name, ".", (us)1) != 0 or temp_dir_entry ->name_length != 1))
        {
            if(print)
            {
                for(us i = 0; i < print_level; i++) cout<<"-";
                cout<<" "<<name;
                if((temp_dir_entry -> file_type & EXT2_D_DTYPE) == EXT2_D_DTYPE) cout<<"/";
                cout<<endl;
            }
            traverse_specific_inode(temp_dir_entry ->inode, print_level + 1, print);
        }
        pos += temp_dir_entry -> length;
    }
}
void traverse_specific_data_block(us data_block_number, us level, us file_type, us print_level, us print)
{
    recover_specific_block_bitmap((data_block_number - first_data_block)/blocks_per_group, (data_block_number - first_data_block)%blocks_per_group);
    us type = 0;
    if(level) type = 2;
    else type = file_type;
    switch(type)
    {
        case 0://regular file
            return;
        case 1://directory
            traverse_specific_directory_entry(data_block_number, print_level, print);
            return;
        case 2://pointer
        {
            us read_size = 0;
            us ans1 = 0;
            while(read_size < block_size)
            {
                us temp_pointer;
                lseek(fd, data_block_number*block_size + read_size, SEEK_SET);
                read(fd, &temp_pointer, sizeof(us));
                if(temp_pointer != 0) traverse_specific_data_block(temp_pointer, level - 1, file_type, print_level, print);
                read_size += sizeof(us);
            }
            
        }
        case 3://empty        
            return;
    }
}
void traverse_specific_inode(us cur_inode, us print_level, us print)
{
    us which_gr = (cur_inode - 1)/inodes_per_group;
    us which_ind = (cur_inode - 1)%inodes_per_group;
    us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size)+ which_gr * sizeof(ext2_block_group_descriptor);
    ext2_block_group_descriptor temp_bgd;
    lseek(fd, pos, SEEK_SET);
    read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
    us inode_table = temp_bgd.inode_table;
    us pos2 = inode_table*block_size + which_ind*inode_size;
    ext2_inode temp_inode;
    lseek(fd, pos2, SEEK_SET);
    read(fd, &temp_inode, sizeof(ext2_inode));
    if(temp_inode.deletion_time != 0) return;
    recover_specific_inode_bitmap(which_gr, which_ind);
    for (us k = 0; k < 12; k++) {
        if (temp_inode.direct_blocks[k] == 0) continue;
        traverse_specific_data_block(temp_inode.direct_blocks[k], 0, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE, print_level, print);
    }
    if (temp_inode.single_indirect != 0) traverse_specific_data_block(temp_inode.single_indirect, 1, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE, print_level, print);
    if (temp_inode.double_indirect != 0) traverse_specific_data_block(temp_inode.double_indirect, 2, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE, print_level, print);
    if (temp_inode.triple_indirect != 0) traverse_specific_data_block(temp_inode.triple_indirect, 3, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE, print_level, print);
    if(must_point.count(cur_inode) == 0) return; 
    auto temp_vector = must_point[cur_inode];
    for(us i = 0; i < 4; i++)
    {
        auto it_set = temp_vector[i].begin();
        while(it_set != temp_vector[i].end())
        {
            traverse_specific_data_block(*it_set, i, (temp_inode.mode & EXT2_I_DTYPE) == EXT2_I_DTYPE, print_level, print);
            it_set++;
        }
    }
}
int main(int argc, char ** args)
{
    if((fd = open(args[1], O_RDWR)) < 0)
    {
        perror("Error when opening image");
        exit(-1);
    }
    us i = 0;
    for (us argIndex = 2; argIndex < argc; ++argIndex)
    {
        file_identifier[i++] = stoi(args[argIndex], nullptr, 16);
    }
    lseek(fd, EXT2_SUPER_BLOCK_POSITION, SEEK_SET);
    ext2_super_block * super_block = new ext2_super_block();
    
    read(fd, super_block, sizeof(ext2_super_block));
    inode_count = super_block -> inode_count;
    block_count = super_block -> block_count;
    reserved_block_count = super_block -> reserved_block_count;
    free_block_count = super_block -> free_block_count;
    free_inode_count = super_block -> free_inode_count;
    log_block_size = super_block -> log_block_size;
    blocks_per_group = super_block -> blocks_per_group;
    inodes_per_group = super_block -> inodes_per_group;
    inode_size = super_block -> inode_size;
    first_non_reserved_inode = super_block -> first_inode;
    first_data_block = super_block -> first_data_block;
    block_size = (us)1024 << log_block_size;
    number_of_group = (block_count - first_data_block)/blocks_per_group + ((block_count - first_data_block)%blocks_per_group != 0);

    ischanged = true;
    while(ischanged)
    {
        directs.clear();
        singles.clear();
        doubles.clear();
        triples.clear();
        visited_blocks.clear();
        ischanged = false;
        traverse_inodes();
        traverse_data_blocks_directly();
        append_new_blocks();
    }
    find_rem_blocks();
    find_rem_inodes();
    find_places_triples_file(0);
    block_bitmap_size = ceil(blocks_per_group/8.0);
    inode_bitmap_size = ceil(inodes_per_group/8.0);
    block_bitmap.resize(number_of_group, vector<uint8_t>(block_bitmap_size));
    inode_bitmap.resize(number_of_group, vector<uint8_t>(inode_bitmap_size));
    for(us i= 0; i < number_of_group; i++)
    {
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + i * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        uint8_t temp_data[inode_bitmap_size], temp_data1[block_bitmap_size];
        lseek(fd, temp_bgd.inode_bitmap*block_size, SEEK_SET);
        read(fd, temp_data, inode_bitmap_size);
        lseek(fd, temp_bgd.block_bitmap*block_size, SEEK_SET);
        read(fd, temp_data1, block_bitmap_size);
        for(us j = 0; j < inode_bitmap_size; j++)
        {
            inode_bitmap[i][j] = temp_data[j];
        }
        for(us j = 0; j < block_bitmap_size; j++)
        {
            block_bitmap[i][j] = temp_data1[j]; 
        }
    }
    recover_block_bitmap_without_data_blocks();
    cout<<"- root/"<<endl;
    traverse_specific_inode(2, 2, 1);
    for(us i = 1; i < first_non_reserved_inode; i++) traverse_specific_inode(i, 0, 0);
    for(us i = 0; i < number_of_group; i++)
    {
        us pos = max((us)EXT2_SUPER_BLOCK_POSITION + EXT2_SUPER_BLOCK_SIZE, block_size) + i * sizeof(ext2_block_group_descriptor);
        ext2_block_group_descriptor temp_bgd;
        lseek(fd, pos, SEEK_SET);
        read(fd, &temp_bgd, sizeof(ext2_block_group_descriptor));
        uint8_t temp_data[inode_bitmap_size], temp_data1[block_bitmap_size];
        for(us j = 0; j < inode_bitmap_size; j++)
        {
            temp_data[j] = inode_bitmap[i][j];
        }
        for(us j = 0; j < block_bitmap_size; j++)
        {
            temp_data1[j] = block_bitmap[i][j];
        }
        lseek(fd, temp_bgd.inode_bitmap*block_size, SEEK_SET);
        write(fd, temp_data, inode_bitmap_size);
        lseek(fd, temp_bgd.block_bitmap*block_size, SEEK_SET);
        write(fd, temp_data1, block_bitmap_size);
        us inode_table = temp_bgd.inode_table;
        for (us j = 0; j < inodes_per_group; j++) {
            us current_inode = i * inodes_per_group + j + 1;
            if(must_point.count(current_inode) == 0) continue;
            us pos2 = inode_table * block_size + j * inode_size;
            ext2_inode temp_inode;
            lseek(fd, pos2, SEEK_SET);
            read(fd, &temp_inode, sizeof(ext2_inode));
            auto set0 = must_point[current_inode][0];
            auto set1 = must_point[current_inode][1];
            auto set2 = must_point[current_inode][2];
            auto set3 = must_point[current_inode][3];
            auto it = set0.begin();
            for(us k = 0; k < 12 and it != set0.end(); k++)
            {
                if(temp_inode.direct_blocks[k] != 0) continue;
                temp_inode.direct_blocks[k] = *it;
                it++;
            }
            if(set1.size()) temp_inode.single_indirect = *set1.begin();
            if(set2.size()) temp_inode.double_indirect = *set2.begin();
            if(set3.size()) temp_inode.triple_indirect = *set3.begin();
            lseek(fd, pos2, SEEK_SET);
            write(fd, &temp_inode, sizeof(ext2_inode));
        }
    }
    traverse_specific_inode(2, 0, 0);
    close(fd);
    delete  super_block;
}
